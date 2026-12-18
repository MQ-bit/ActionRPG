// Copyright Epic Games, Inc. All Rights Reserved.

#include "Animation/ARAnimAssetLibrary.h"

#include "Animation/BlendSpace.h"
#include "Animation/MirrorDataTable.h"

#if WITH_EDITOR
#include "Animation/AnimBlueprint.h"
#include "AnimGraphNode_Inertialization.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_SaveCachedPose.h"
#include "AnimGraphNode_Slot.h"
#include "AnimGraphNode_UseCachedPose.h"
#include "Chooser.h"
#include "Algo/AnyOf.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "FloatRangeColumn.h"
#include "GameplayTagColumn.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "ObjectChooser_Asset.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchDerivedData.h"
#include "PoseSearch/PoseSearchIndex.h"
#include "PoseSearch/PoseSearchSchema.h"
#include "Serialization/ArchiveReplaceObjectRef.h"
#include "UObject/UObjectHash.h"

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

	/** The node's property access bindings, or null. Reached by reflection: the binding object's class is in a private AnimGraph header. */
	TMap<FName, FAnimGraphNodePropertyBinding>* GetPropertyBindings(UAnimGraphNode_Base* Node, UObject*& OutBinding)
	{
		const FObjectProperty* BindingProperty = FindFProperty<FObjectProperty>(Node->GetClass(), TEXT("Binding"));
		OutBinding = BindingProperty ? BindingProperty->GetObjectPropertyValue_InContainer(Node) : nullptr;
		const FMapProperty* Map = OutBinding ? FindFProperty<FMapProperty>(OutBinding->GetClass(), TEXT("PropertyBindings")) : nullptr;
		const FStructProperty* Value = Map ? CastField<FStructProperty>(Map->ValueProp) : nullptr;
		return Value && Value->Struct == FAnimGraphNodePropertyBinding::StaticStruct()
			? Map->ContainerPtrToValuePtr<TMap<FName, FAnimGraphNodePropertyBinding>>(OutBinding)
			: nullptr;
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

int32 UARAnimAssetLibrary::RebindPropertyAccess(UAnimBlueprint* AnimBlueprint, const FString& From, const FString& To)
{
#if WITH_EDITOR
	if (!AnimBlueprint || From.IsEmpty() || To.IsEmpty())
	{
		return 0;
	}
	TArray<UAnimGraphNode_Base*> Nodes;
	FBlueprintEditorUtils::GetAllNodesOfClass(AnimBlueprint, Nodes);
	int32 Changed = 0;
	for (UAnimGraphNode_Base* Node : Nodes)
	{
		UObject* Binding = nullptr;
		TMap<FName, FAnimGraphNodePropertyBinding>* Bindings = GetPropertyBindings(Node, Binding);
		if (!Bindings)
		{
			continue;
		}
		for (TPair<FName, FAnimGraphNodePropertyBinding>& Pair : *Bindings)
		{
			FAnimGraphNodePropertyBinding& Bound = Pair.Value;
			for (FString& Segment : Bound.PropertyPath)
			{
				if (Segment == From)
				{
					Node->Modify();
					Binding->Modify();
					Segment = To;
					Bound.PathAsText = FText::FromString(Bound.PathAsText.ToString().Replace(*From, *To));
					++Changed;
				}
			}
		}
	}
	if (Changed > 0)
	{
		Compile(AnimBlueprint);
	}
	return Changed;
#else
	return 0;
#endif
}

bool UARAnimAssetLibrary::BindNodePropertyToFunction(UAnimBlueprint* AnimBlueprint, const FString& NodeAnchor, FName PropertyName, FName Function)
{
#if WITH_EDITOR
	const UClass* Class = AnimBlueprint ? AnimBlueprint->SkeletonGeneratedClass.Get() : nullptr;
	const UFunction* Getter = Class ? Class->FindFunctionByName(Function) : nullptr;
	if (!Getter || !Getter->GetReturnProperty())
	{
		return false;
	}
	TArray<UAnimGraphNode_Base*> Nodes;
	FBlueprintEditorUtils::GetAllNodesOfClass(AnimBlueprint, Nodes);
	for (UAnimGraphNode_Base* Node : Nodes)
	{
		UObject* Binding = nullptr;
		TMap<FName, FAnimGraphNodePropertyBinding>* Bindings = GetPropertyBindings(Node, Binding);
		const bool bAnchored = Bindings && Algo::AnyOf(*Bindings, [&NodeAnchor](const TPair<FName, FAnimGraphNodePropertyBinding>& Pair)
		{
			return Pair.Value.PropertyPath.Contains(NodeAnchor);
		});
		if (!bAnchored || !Node->GetFNodeType() || !FindFProperty<FProperty>(Node->GetFNodeType(), PropertyName))
		{
			continue;
		}
		// Filled as the editor's binding widget fills it when a function is picked for a pin.
		FAnimGraphNodePropertyBinding Bound;
		Bound.PropertyName = PropertyName;
		Bound.PropertyPath = {Function.ToString()};
		Bound.PathAsText = FText::FromName(Function);
		Bound.Type = EAnimGraphNodePropertyBindingType::Function;
		Bound.bIsBound = true;
		GetDefault<UEdGraphSchema_K2>()->ConvertPropertyToPinType(Getter->GetReturnProperty(), Bound.PinType);
		Bound.PromotedPinType = Bound.PinType;
		Node->Modify();
		Binding->Modify();
		Bindings->Add(PropertyName, Bound);
		Node->ReconstructNode();
		return Compile(AnimBlueprint);
	}
	return false;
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

bool UARAnimAssetLibrary::SetPoseSearchAnimations(UObject* Database, const TArray<UAnimSequenceBase*>& Animations, const TArray<float>& StartTimes, const TArray<float>& EndTimes,
	int32 MirrorOption)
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
		Entry.MirrorOption = static_cast<EPoseSearchMirrorOption>(FMath::Clamp(MirrorOption, 0, 2));
		Target->AddAnimationAsset(Entry);
	}
	Target->MarkPackageDirty();
	return BuildPoseSearchIndex(Target);
#else
	return false;
#endif
}

bool UARAnimAssetLibrary::SetPoseSearchSchemaMirrorTable(UObject* Schema, UMirrorDataTable* MirrorTable)
{
#if WITH_EDITOR
	UPoseSearchSchema* Target = Cast<UPoseSearchSchema>(Schema);
	const FArrayProperty* Skeletons = FindFProperty<FArrayProperty>(UPoseSearchSchema::StaticClass(), TEXT("Skeletons"));
	const FStructProperty* Entry = Skeletons ? CastField<FStructProperty>(Skeletons->Inner) : nullptr;
	const FObjectProperty* Table = Entry ? FindFProperty<FObjectProperty>(Entry->Struct, TEXT("MirrorDataTable")) : nullptr;
	if (!IsValid(Target) || !IsValid(MirrorTable) || !Table)
	{
		return false;
	}
	FScriptArrayHelper Array(Skeletons, Skeletons->ContainerPtrToValuePtr<void>(Target));
	if (Array.Num() == 0)
	{
		return false;
	}
	Target->Modify();
	for (int32 Index = 0; Index < Array.Num(); ++Index)
	{
		Table->SetObjectPropertyValue(Table->ContainerPtrToValuePtr<void>(Array.GetRawPtr(Index)), MirrorTable);
	}
	FPropertyChangedEvent Changed(const_cast<FArrayProperty*>(Skeletons));
	Target->PostEditChangeProperty(Changed);
	Target->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

bool UARAnimAssetLibrary::ReplacePoseSearchAnimationAssets(UObject* Database, const UObject* SourceDatabase, const TArray<UObject*>& NewAssets)
{
#if WITH_EDITOR
	UPoseSearchDatabase* Target = Cast<UPoseSearchDatabase>(Database);
	const UPoseSearchDatabase* Source = Cast<UPoseSearchDatabase>(SourceDatabase);
	if (!IsValid(Target) || !IsValid(Source) || Target == Source)
	{
		UE_LOG(LogTemp, Error, TEXT("Pose Search requires two distinct databases: %s -> %s"), *GetPathNameSafe(SourceDatabase), *GetPathNameSafe(Database));
		return false;
	}
	const int32 Count = Source->GetNumAnimationAssets();
	if (Count == 0 || Count != Target->GetNumAnimationAssets() || Count != NewAssets.Num())
	{
		UE_LOG(LogTemp, Error, TEXT("%s: invalid Pose Search row counts (source %d, target %d, replacements %d)"),
			*Target->GetPathName(), Count, Target->GetNumAnimationAssets(), NewAssets.Num());
		return false;
	}

	// Validate the entire batch before Modify so a bad last row cannot leave a partial remap.
	TArray<FPoseSearchDatabaseAnimationAsset> Rows;
	Rows.Reserve(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FPoseSearchDatabaseAnimationAsset* Original = Source->GetDatabaseAnimationAsset(Index);
		const FPoseSearchDatabaseAnimationAsset* Current = Target->GetDatabaseAnimationAsset(Index);
		UObject* OldAsset = Original ? Original->AnimAsset.Get() : nullptr;
		UObject* NewAsset = NewAssets[Index];
		if (!Current || !IsValid(OldAsset) || !IsValid(NewAsset) || OldAsset->GetClass() != NewAsset->GetClass()
			|| !FPoseSearchDatabaseAnimationAsset::IsAnimAssetClassSupported(NewAsset->GetClass()))
		{
			UE_LOG(LogTemp, Error, TEXT("%s: missing row or incompatible asset type at row %d (%s -> %s)"),
				*Target->GetPathName(), Index, *GetPathNameSafe(OldAsset), *GetPathNameSafe(NewAsset));
			return false;
		}
		// Mirrored paths preserve the asset name, including for adjacent clips of the same class.
		if (OldAsset->GetFName() != NewAsset->GetFName() || Current->BranchInId != Original->BranchInId
			|| (Current->AnimAsset != OldAsset && Current->AnimAsset != NewAsset))
		{
			UE_LOG(LogTemp, Error, TEXT("%s: Pose Search order mismatch at row %d (source %s, target %s, replacement %s)"),
				*Target->GetPathName(), Index, *OldAsset->GetPathName(), *GetPathNameSafe(Current->AnimAsset.Get()), *NewAsset->GetPathName());
			return false;
		}
		Rows.Add_GetRef(*Original).AnimAsset = NewAsset;
	}
	Target->Modify();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		Target->SetAnimationAssetAt(Rows[Index], Index);
	}
	Target->PostEditChange();
	Target->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

#if WITH_EDITOR
namespace
{
	bool WaitForPoseSearchIndex(const UPoseSearchDatabase* Target)
	{
		using namespace UE::PoseSearch;
		if (!IsInGameThread() || !IsValid(Target) || !IsValid(Target->Schema.Get()) || Target->GetNumAnimationAssets() == 0)
		{
			return false;
		}
		// ContinueRequest alone asserts when this process has not started a task for the database yet.
		if (FAsyncPoseSearchDatabasesManagement::RequestAsyncBuildIndex(Target,
			ERequestAsyncBuildFlag::NewRequest | ERequestAsyncBuildFlag::WaitForCompletion) == EAsyncBuildIndexResult::Failed)
		{
			return false;
		}
		// A new request for unchanged data can still report InProgress.
		if (FAsyncPoseSearchDatabasesManagement::RequestAsyncBuildIndex(Target,
			ERequestAsyncBuildFlag::ContinueRequest | ERequestAsyncBuildFlag::WaitForCompletion) != EAsyncBuildIndexResult::Success)
		{
			return false;
		}
		// FSearchIndexBase::IsEmpty is not exported by PoseSearch in UE 5.9.
		const FSearchIndex& Index = Target->GetSearchIndex();
		return !Index.Assets.IsEmpty() && Index.GetNumPoses() > 0;
	}
}
#endif

bool UARAnimAssetLibrary::BuildPoseSearchIndex(UObject* Database)
{
#if WITH_EDITOR
	return WaitForPoseSearchIndex(Cast<UPoseSearchDatabase>(Database));
#else
	return false;
#endif
}

bool UARAnimAssetLibrary::IsPoseSearchIndexReady(UObject* Database)
{
#if WITH_EDITOR
	return WaitForPoseSearchIndex(Cast<UPoseSearchDatabase>(Database));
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

int32 UARAnimAssetLibrary::ReplaceAssetReferences(UObject* Asset, const TArray<UObject*>& From, const TArray<UObject*>& To)
{
#if WITH_EDITOR
	if (!IsValid(Asset) || From.Num() != To.Num())
	{
		UE_LOG(LogTemp, Error, TEXT("ReplaceAssetReferences needs an asset and matching lists: %s"), *GetPathNameSafe(Asset));
		return -1;
	}
	TMap<UObject*, UObject*> Map;
	for (int32 Index = 0; Index < From.Num(); ++Index)
	{
		if (!IsValid(From[Index]) || !IsValid(To[Index]) || From[Index]->GetClass() != To[Index]->GetClass())
		{
			UE_LOG(LogTemp, Error, TEXT("%s: bad pair %d (%s -> %s)"), *Asset->GetPathName(), Index, *GetPathNameSafe(From[Index]), *GetPathNameSafe(To[Index]));
			return -1;
		}
		Map.Add(From[Index], To[Index]);
		// Graph pins and linked layer nodes hold the generated class, not the Blueprint asset.
		const UBlueprint* OldBlueprint = Cast<UBlueprint>(From[Index]);
		const UBlueprint* NewBlueprint = Cast<UBlueprint>(To[Index]);
		if (OldBlueprint && NewBlueprint && OldBlueprint->GeneratedClass && NewBlueprint->GeneratedClass)
		{
			Map.Add(OldBlueprint->GeneratedClass, NewBlueprint->GeneratedClass);
		}
	}
	TArray<UObject*> Objects;
	GetObjectsWithPackage(Asset->GetPackage(), Objects);
	int32 Count = 0;
	for (UObject* Object : Objects)
	{
		Object->Modify();
		FArchiveReplaceObjectRef<UObject> Replacer(Object, Map, EArchiveReplaceObjectFlags::IgnoreOuterRef | EArchiveReplaceObjectFlags::IgnoreArchetypeRef);
		Count += Replacer.GetCount();
	}
	if (UBlueprint* Blueprint = Cast<UBlueprint>(Asset))
	{
		FBlueprintEditorUtils::RefreshAllNodes(Blueprint);
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
	}
	else
	{
		Asset->PostEditChange();
	}
	Asset->MarkPackageDirty();
	return Count;
#else
	return -1;
#endif
}

TArray<FString> UARAnimAssetLibrary::GetPoseSearchRows(UObject* Database)
{
	TArray<FString> Rows;
#if WITH_EDITOR
	const UPoseSearchDatabase* Target = Cast<UPoseSearchDatabase>(Database);
	if (!IsValid(Target))
	{
		return Rows;
	}
	for (int32 Index = 0; Index < Target->GetNumAnimationAssets(); ++Index)
	{
		const FPoseSearchDatabaseAnimationAsset* Row = Target->GetDatabaseAnimationAsset(Index);
		if (!Row)
		{
			continue;
		}
		// Copies keep asset names but not paths, so the path is left out of the comparison.
		FPoseSearchDatabaseAnimationAsset Settings = *Row;
		Settings.AnimAsset = nullptr;
		FString Text;
		FPoseSearchDatabaseAnimationAsset::StaticStruct()->ExportText(Text, &Settings, nullptr, nullptr, PPF_None, nullptr);
		Rows.Add(GetNameSafe(Row->AnimAsset.Get()) + TEXT("|") + Text);
	}
#endif
	return Rows;
}
int32 UARAnimAssetLibrary::AddMissingMirrorRows(UMirrorDataTable* MirrorTable)
{
#if WITH_EDITOR
	if (!IsValid(MirrorTable) || !MirrorTable->Skeleton)
	{
		return -1;
	}
	const int32 Before = MirrorTable->GetRowMap().Num();
	MirrorTable->Modify();
	MirrorTable->UpdateFromFindReplaceExpressions(UMirrorDataTable::FFindReplaceOptions::AddMissingOnly());
	MirrorTable->MarkPackageDirty();
	return MirrorTable->GetRowMap().Num() - Before;
#else
	return -1;
#endif
}