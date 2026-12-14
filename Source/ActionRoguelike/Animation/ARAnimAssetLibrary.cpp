// Copyright Epic Games, Inc. All Rights Reserved.

#include "Animation/ARAnimAssetLibrary.h"

#include "Animation/BlendSpace.h"

#if WITH_EDITOR
#include "Animation/AnimBlueprint.h"
#include "AnimGraphNode_Inertialization.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_SaveCachedPose.h"
#include "AnimGraphNode_Slot.h"
#include "AnimGraphNode_UseCachedPose.h"
#include "Chooser.h"
#include "EdGraph/EdGraph.h"
#include "FloatRangeColumn.h"
#include "GameplayTagColumn.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "ObjectChooser_Asset.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchDerivedData.h"

namespace
{
	template <typename NodeType>
	NodeType* FindGraphNode(const UEdGraph* Graph, TFunctionRef<bool(const NodeType&)> Matches = [](const NodeType&) { return true; })
	{
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (NodeType* Typed = Cast<NodeType>(Node); Typed && Matches(*Typed))
			{
				return Typed;
			}
		}
		return nullptr;
	}

	UEdGraph* FindAnimGraph(const UAnimBlueprint* AnimBlueprint)
	{
		if (AnimBlueprint)
		{
			for (UEdGraph* Graph : AnimBlueprint->FunctionGraphs)
			{
				if (Graph && Graph->GetFName() == TEXT("AnimGraph"))
				{
					return Graph;
				}
			}
		}
		return nullptr;
	}

	/** The pin the output pose reads (the root's input), or null when it is not linked to exactly one node. */
	UEdGraphPin* FindOutputPin(const UEdGraph* Graph)
	{
		const UAnimGraphNode_Root* Root = Graph ? FindGraphNode<UAnimGraphNode_Root>(Graph) : nullptr;
		UEdGraphPin* Pin = Root ? Root->FindPin(TEXT("Result"), EGPD_Input) : nullptr;
		return (Pin && Pin->LinkedTo.Num() == 1) ? Pin : nullptr;
	}

	/** Setup runs before the pins are made: nodes like the layered blend make their pins from their settings. */
	template <typename NodeType>
	NodeType* PlaceNode(UEdGraph* Graph, const UEdGraphNode* Near, int32 OffsetX, int32 OffsetY, TFunctionRef<void(NodeType&)> Setup = [](NodeType&) {})
	{
		NodeType* Node = NewObject<NodeType>(Graph, NAME_None, RF_Transactional);
		Setup(*Node);
		Graph->AddNode(Node, false, false);
		Node->CreateNewGuid();
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();
		Node->NodePosX = Near->NodePosX + OffsetX;
		Node->NodePosY = Near->NodePosY + OffsetY;
		return Node;
	}

	bool Link(UEdGraphNode* From, const TCHAR* FromPin, UEdGraphNode* To, const TCHAR* ToPin)
	{
		UEdGraphPin* Output = From->FindPin(FromPin, EGPD_Output);
		UEdGraphPin* Input = To->FindPin(ToPin, EGPD_Input);
		if (!Output || !Input)
		{
			return false;
		}
		Output->MakeLinkTo(Input);
		return true;
	}

	bool Compile(UAnimBlueprint* AnimBlueprint)
	{
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(AnimBlueprint);
		FKismetEditorUtilities::CompileBlueprint(AnimBlueprint);
		return AnimBlueprint->Status != BS_Error;
	}
}
#endif

bool UARAnimAssetLibrary::ResampleBlendSpace(UBlendSpace* BlendSpace)
{
#if WITH_EDITOR
	if (!BlendSpace)
	{
		return false;
	}
	BlendSpace->Modify();
	BlendSpace->ValidateSampleData();
	BlendSpace->ResampleData();
	BlendSpace->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

bool UARAnimAssetLibrary::AddOutputInertialization(UAnimBlueprint* AnimBlueprint)
{
#if WITH_EDITOR
	UEdGraph* Graph = FindAnimGraph(AnimBlueprint);
	UEdGraphPin* OutputPin = FindOutputPin(Graph);
	if (!OutputPin)
	{
		return false;
	}
	UEdGraphPin* Source = OutputPin->LinkedTo[0];
	if (Source->GetOwningNode()->IsA<UAnimGraphNode_Inertialization>())
	{
		return true;
	}
	Graph->Modify();
	UAnimGraphNode_Inertialization* Node = PlaceNode<UAnimGraphNode_Inertialization>(Graph, OutputPin->GetOwningNode(), -250, 0);
	UEdGraphPin* Input = Node->FindPin(TEXT("Source"), EGPD_Input);
	UEdGraphPin* Output = Node->FindPin(TEXT("Pose"), EGPD_Output);
	if (!Input || !Output)
	{
		Graph->RemoveNode(Node);
		return false;
	}
	OutputPin->BreakLinkTo(Source);
	Output->MakeLinkTo(OutputPin);
	Source->MakeLinkTo(Input);
	return Compile(AnimBlueprint);
#else
	return false;
#endif
}

bool UARAnimAssetLibrary::AddLayeredSlot(UAnimBlueprint* AnimBlueprint, const UAnimBlueprint* Reference, FName SlotName)
{
#if WITH_EDITOR
	UEdGraph* Graph = FindAnimGraph(AnimBlueprint);
	const UEdGraph* ReferenceGraph = FindAnimGraph(Reference);
	UEdGraphPin* OutputPin = FindOutputPin(Graph);
	if (!OutputPin || !ReferenceGraph)
	{
		return false;
	}
	auto HasSlotName = [SlotName](const UAnimGraphNode_Slot& Slot) { return Slot.Node.SlotName == SlotName; };
	if (FindGraphNode<UAnimGraphNode_Slot>(Graph, HasSlotName))
	{
		return true;
	}
	const UAnimGraphNode_Slot* ReferenceSlot = FindGraphNode<UAnimGraphNode_Slot>(ReferenceGraph, HasSlotName);
	const UEdGraphPin* ReferenceSlotOutput = ReferenceSlot ? ReferenceSlot->FindPin(TEXT("Pose"), EGPD_Output) : nullptr;
	const UAnimGraphNode_LayeredBoneBlend* ReferenceBlend = (ReferenceSlotOutput && ReferenceSlotOutput->LinkedTo.Num() == 1)
		? Cast<UAnimGraphNode_LayeredBoneBlend>(ReferenceSlotOutput->LinkedTo[0]->GetOwningNode()) : nullptr;
	if (!ReferenceBlend)
	{
		return false;
	}

	// The layer goes before a final Inertialization node, so that node still blends the slot's montages.
	UEdGraphPin* Target = OutputPin;
	if (UEdGraphNode* Last = OutputPin->LinkedTo[0]->GetOwningNode(); Last->IsA<UAnimGraphNode_Inertialization>())
	{
		Target = Last->FindPin(TEXT("Source"), EGPD_Input);
		if (!Target || Target->LinkedTo.Num() != 1)
		{
			return false;
		}
	}
	UEdGraphPin* Source = Target->LinkedTo[0];
	UEdGraphNode* Near = Target->GetOwningNode();

	Graph->Modify();
	UAnimGraphNode_SaveCachedPose* Save = PlaceNode<UAnimGraphNode_SaveCachedPose>(Graph, Near, -1050, 0);
	Save->CacheName = FString::Printf(TEXT("Before%s"), *SlotName.ToString());
	auto UseSaved = [Save](UAnimGraphNode_UseCachedPose& Use) { Use.SaveCachedPoseNode = Save; };
	UAnimGraphNode_UseCachedPose* Base = PlaceNode<UAnimGraphNode_UseCachedPose>(Graph, Near, -800, 0, UseSaved);
	UAnimGraphNode_UseCachedPose* Layer = PlaceNode<UAnimGraphNode_UseCachedPose>(Graph, Near, -800, 150, UseSaved);
	UAnimGraphNode_Slot* Slot = PlaceNode<UAnimGraphNode_Slot>(Graph, Near, -550, 150,
		[ReferenceSlot](UAnimGraphNode_Slot& New) { New.Node = ReferenceSlot->Node; });
	UAnimGraphNode_LayeredBoneBlend* Blend = PlaceNode<UAnimGraphNode_LayeredBoneBlend>(Graph, Near, -300, 0,
		[ReferenceBlend](UAnimGraphNode_LayeredBoneBlend& New) { New.Node = ReferenceBlend->Node; });

	UEdGraphPin* SaveInput = Save->FindPin(TEXT("Pose"), EGPD_Input);
	UEdGraphPin* BlendOutput = Blend->FindPin(TEXT("Pose"), EGPD_Output);
	if (!SaveInput || !BlendOutput
		|| !Link(Base, TEXT("Pose"), Blend, TEXT("BasePose"))
		|| !Link(Layer, TEXT("Pose"), Slot, TEXT("Source"))
		|| !Link(Slot, TEXT("Pose"), Blend, TEXT("BlendPoses_0")))
	{
		for (UEdGraphNode* Node : TArray<UEdGraphNode*>{Save, Base, Layer, Slot, Blend})
		{
			Graph->RemoveNode(Node);
		}
		return false;
	}
	Target->BreakLinkTo(Source);
	BlendOutput->MakeLinkTo(Target);
	Source->MakeLinkTo(SaveInput);
	return Compile(AnimBlueprint);
#else
	return false;
#endif
}

TArray<FString> UARAnimAssetLibrary::GetTranslationRetargeting(const USkeleton* Skeleton)
{
	TArray<FString> Lines;
	if (!Skeleton)
	{
		return Lines;
	}
	Lines.Add(FString::Printf(TEXT("UseRetargetModesFromCompatibleSkeleton=%s"),
		Skeleton->GetUseRetargetModesFromCompatibleSkeleton() ? TEXT("true") : TEXT("false")));
	const UEnum* ModeEnum = StaticEnum<EBoneTranslationRetargetingMode::Type>();
	const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
	for (int32 Index = 0; Index < Bones.GetNum(); ++Index)
	{
		Lines.Add(FString::Printf(TEXT("%s=%s"), *Bones.GetBoneName(Index).ToString(),
			*ModeEnum->GetNameStringByValue(Skeleton->GetBoneTranslationRetargetingMode(Index))));
	}
	return Lines;
}

bool UARAnimAssetLibrary::SetTranslationRetargeting(USkeleton* Skeleton, FName BoneName,
	TEnumAsByte<EBoneTranslationRetargetingMode::Type> Mode, bool bChildrenToo)
{
#if WITH_EDITOR
	const int32 Index = Skeleton ? Skeleton->GetReferenceSkeleton().FindBoneIndex(BoneName) : INDEX_NONE;
	if (Index == INDEX_NONE)
	{
		return false;
	}
	Skeleton->Modify();
	Skeleton->SetBoneTranslationRetargetingMode(Index, Mode, bChildrenToo);
	Skeleton->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

#if WITH_EDITOR
namespace
{
	FFloatRangeColumn* FindFloatRangeColumn(UObject* ChooserTable, FName NestedTable, int32 Column)
	{
		UChooserTable* Table = Cast<UChooserTable>(ChooserTable);
		if (Table && !NestedTable.IsNone())
		{
			Table = FindObject<UChooserTable>(Table, *NestedTable.ToString());
		}
		return (Table && Table->ColumnsStructs.IsValidIndex(Column)) ? Table->ColumnsStructs[Column].GetMutablePtr<FFloatRangeColumn>() : nullptr;
	}
}
#endif

bool UARAnimAssetLibrary::SetChooserFloatRange(UObject* ChooserTable, FName NestedTable, int32 Column, int32 Row, float Min, float Max)
{
#if WITH_EDITOR
	FFloatRangeColumn* Range = FindFloatRangeColumn(ChooserTable, NestedTable, Column);
	if (!Range || !Range->RowValues.IsValidIndex(Row))
	{
		return false;
	}
	ChooserTable->Modify();
	FChooserFloatRangeRowData& Cell = Range->RowValues[Row];
	Cell.Min = Min;
	Cell.Max = Max;
	Cell.bNoMin = false;
	Cell.bNoMax = false;
	ChooserTable->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

TArray<FString> UARAnimAssetLibrary::GetChooserFloatRanges(UObject* ChooserTable, FName NestedTable, int32 Column)
{
	TArray<FString> Cells;
#if WITH_EDITOR
	if (const FFloatRangeColumn* Range = FindFloatRangeColumn(ChooserTable, NestedTable, Column))
	{
		for (const FChooserFloatRangeRowData& Cell : Range->RowValues)
		{
			Cells.Add(FString::Printf(TEXT("%s..%s"), Cell.bNoMin ? TEXT("-inf") : *FString::SanitizeFloat(Cell.Min),
				Cell.bNoMax ? TEXT("inf") : *FString::SanitizeFloat(Cell.Max)));
		}
	}
#endif
	return Cells;
}

bool UARAnimAssetLibrary::SetMontageSegments(UAnimMontage* Montage, const TArray<UAnimSequenceBase*>& Animations, const TArray<float>& StartTimes, const TArray<float>& EndTimes)
{
#if WITH_EDITOR
	if (!Montage || Montage->SlotAnimTracks.IsEmpty() || Animations.IsEmpty() || Animations.Num() != StartTimes.Num() || Animations.Num() != EndTimes.Num())
	{
		return false;
	}
	for (int32 Index = 0; Index < Animations.Num(); ++Index)
	{
		if (!Animations[Index] || EndTimes[Index] <= StartTimes[Index])
		{
			return false;
		}
	}
	Montage->Modify();
	FAnimTrack& Track = Montage->SlotAnimTracks[0].AnimTrack;
	Track.AnimSegments.Reset();
	for (int32 Index = 0; Index < Animations.Num(); ++Index)
	{
		FAnimSegment Segment;
		Segment.SetAnimReference(Animations[Index]);
		Segment.StartPos = Track.GetLength();
		Segment.AnimStartTime = StartTimes[Index];
		Segment.AnimEndTime = EndTimes[Index];
		Track.AnimSegments.Add(Segment);
	}
	Montage->SetCompositeLength(Track.GetLength());
	Montage->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

bool UARAnimAssetLibrary::SetPoseSearchAnimations(UObject* Database, const TArray<UAnimSequenceBase*>& Animations, const TArray<float>& StartTimes, const TArray<float>& EndTimes)
{
#if WITH_EDITOR
	UPoseSearchDatabase* Target = Cast<UPoseSearchDatabase>(Database);
	if (!Target || Animations.IsEmpty() || Animations.Num() != StartTimes.Num() || Animations.Num() != EndTimes.Num() || Animations.Contains(nullptr))
	{
		return false;
	}
	Target->Modify();
	for (int32 Index = Target->GetNumAnimationAssets() - 1; Index >= 0; --Index)
	{
		Target->RemoveAnimationAssetAt(Index);
	}
	for (int32 Index = 0; Index < Animations.Num(); ++Index)
	{
		FPoseSearchDatabaseAnimationAsset Entry;
		Entry.AnimAsset = Animations[Index];
		Entry.SamplingRange = FFloatInterval(StartTimes[Index], EndTimes[Index]);
		Target->AddAnimationAsset(Entry);
	}
	Target->MarkPackageDirty();
	using namespace UE::PoseSearch;
	FAsyncPoseSearchDatabasesManagement::RequestAsyncBuildIndex(Target, ERequestAsyncBuildFlag::NewRequest | ERequestAsyncBuildFlag::WaitForCompletion);
	// Asked again: a new request for contents that did not change reports "in progress" although the index is there.
	return FAsyncPoseSearchDatabasesManagement::RequestAsyncBuildIndex(Target, ERequestAsyncBuildFlag::ContinueRequest | ERequestAsyncBuildFlag::WaitForCompletion)
		== EAsyncBuildIndexResult::Success;
#else
	return false;
#endif
}

bool UARAnimAssetLibrary::SetChooserAssetRow(UObject* ChooserTable, const TArray<FString>& TagsPerColumn, UObject* Asset)
{
#if WITH_EDITOR
	UChooserTable* Table = Cast<UChooserTable>(ChooserTable);
	if (!Table || !Asset || TagsPerColumn.Num() != Table->ColumnsStructs.Num())
	{
		return false;
	}
	TArray<FGameplayTagContainer> Cells;
	for (const FString& Names : TagsPerColumn)
	{
		TArray<FString> Parts;
		Names.ParseIntoArray(Parts, TEXT(","));
		FGameplayTagContainer& Cell = Cells.AddDefaulted_GetRef();
		for (const FString& Name : Parts)
		{
			const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(FName(*Name.TrimStartAndEnd()), false);
			if (!Tag.IsValid())
			{
				return false;
			}
			Cell.AddTag(Tag);
		}
	}

	Table->Modify();
	int32 Row = Table->ResultsStructs.IndexOfByPredicate([Asset](const FInstancedStruct& Result)
	{
		const FAssetChooser* Chooser = Result.GetPtr<FAssetChooser>();
		return Chooser && Chooser->Asset == Asset;
	});
	if (Row == INDEX_NONE)
	{
		Row = Table->ResultsStructs.Num();
		FAssetChooser Result;
		Result.Asset = Asset;
		Table->ResultsStructs.Add(FInstancedStruct::Make(Result));
		Table->DisabledRows.Add(false);
		for (FInstancedStruct& Column : Table->ColumnsStructs)
		{
			Column.GetMutable<FChooserColumnBase>().SetNumRows(Row + 1);
		}
	}
	for (int32 Index = 0; Index < Cells.Num(); ++Index)
	{
		if (FGameplayTagColumn* Column = Table->ColumnsStructs[Index].GetMutablePtr<FGameplayTagColumn>())
		{
			Column->RowValues[Row] = Cells[Index];
		}
	}
	Table->Compile(true);
	Table->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}
