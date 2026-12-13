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
#include "EdGraph/EdGraph.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"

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
	OutputPin->BreakLinkTo(Source);
	UEdGraphPin* Input = Node->FindPin(TEXT("Source"), EGPD_Input);
	if (!Input || !Link(Node, TEXT("Pose"), OutputPin->GetOwningNode(), TEXT("Result")))
	{
		return false;
	}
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

	Target->BreakLinkTo(Source);
	UEdGraphPin* SaveInput = Save->FindPin(TEXT("Pose"), EGPD_Input);
	if (!SaveInput
		|| !Link(Base, TEXT("Pose"), Blend, TEXT("BasePose"))
		|| !Link(Layer, TEXT("Pose"), Slot, TEXT("Source"))
		|| !Link(Slot, TEXT("Pose"), Blend, TEXT("BlendPoses_0"))
		|| !Link(Blend, TEXT("Pose"), Near, *Target->PinName.ToString()))
	{
		return false;
	}
	Source->MakeLinkTo(SaveInput);
	return Compile(AnimBlueprint);
#else
	return false;
#endif
}
