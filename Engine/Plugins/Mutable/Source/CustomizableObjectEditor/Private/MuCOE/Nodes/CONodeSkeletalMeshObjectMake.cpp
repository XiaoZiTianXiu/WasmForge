// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodeSkeletalMeshObjectMake.h"

#include "CONodeComponentSkeletalMesh.h"
#include "CONodeSkeletalMeshMake_V2.h"
#include "CONodeSkeletalMeshModify.h"
#include "CustomizableObjectNodeComponent.h"
#include "CustomizableObjectNodeStaticString.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "MuCO/CustomizableObject.h"
#include "MuCOE/CustomizableObjectSchemaActions.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/GraphTraversal.h"
#include "MuCOE/SkeletalMeshLODSettingsAccess.h"
#include "MuR/Operations.h"

#include "ScopedTransaction.h"
#include "MuCO/CustomizableObjectCustomVersion.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodeSkeletalMeshObjectMake)

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


static_assert(MUTABLE_MAX_LOD_COUNT == 15, "Update the ClampMax metadata of UCONodeSkeletalMeshObjectMake::NumLODs, which cannot use the macro.");


UCONodeSkeletalMeshObjectMake::UCONodeSkeletalMeshObjectMake()
{
	const FString CVarName = TEXT("r.SkeletalMesh.MinLodQualityLevel");
	const FString ScalabilitySectionName = TEXT("ViewDistanceQuality");
	LODSettings_DEPRECATED.MinQualityLevelLOD.SetQualityLevelCVarForCooking(*CVarName, *ScalabilitySectionName);

	LODInfo.SetNum(NumLODs);
}


void UCONodeSkeletalMeshObjectMake::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (const FProperty* PropertyThatChanged = PropertyChangedEvent.Property)
	{
		if (PropertyThatChanged->GetFName() == GET_MEMBER_NAME_CHECKED(UCONodeSkeletalMeshObjectMake, NumLODs))
		{
			// LODInfo is EditFixedSize, so NumLODs is the only thing that can resize it.
			LODInfo.SetNum(NumLODs);
		}
	}
}


FText UCONodeSkeletalMeshObjectMake::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("Skeletal_Mesh_Make_Node_Title", "Skeletal Mesh Object Make");
}


FLinearColor UCONodeSkeletalMeshObjectMake::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);
}


void UCONodeSkeletalMeshObjectMake::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	MeshNamePin = CustomCreatePin(EEdGraphPinDirection::EGPD_Input, UEdGraphSchema_CustomizableObject::PC_String, TEXT("Name"), LOCTEXT("Name", "Name"));
	SkeletalMeshPin = CustomCreatePin(EEdGraphPinDirection::EGPD_Input, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);

	PassthroughSkeletalMeshPin = CustomCreatePin(EEdGraphPinDirection::EGPD_Output, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh_Passthrough);
}


bool UCONodeSkeletalMeshObjectMake::CanRenamePin(const UEdGraphPin& Pin) const
{
	return Pin.PinType.PinCategory == UEdGraphSchema_CustomizableObject::PC_String;
}


FText UCONodeSkeletalMeshObjectMake::GetPinEditableName(const UEdGraphPin& Pin) const
{
	const UEdGraphPin* ComponentPin = MeshNamePin.Get();
	if (ComponentPin && ComponentPin->PinId == Pin.PinId)
	{
		return FText::FromString(GetSkeletalMeshName());
	}

	return FText::GetEmpty();
}


void UCONodeSkeletalMeshObjectMake::SetPinEditableName(const UEdGraphPin& Pin, const FText& InValue)
{
	const UEdGraphPin* ComponentPin = MeshNamePin.Get();
	if (ComponentPin && ComponentPin->PinId == Pin.PinId)
	{
		FScopedTransaction LocalTransaction(LOCTEXT("UCONodeSkeletalMeshMake_SetSKMPinEditableNameTransaction", "Change SKMName PinName"));
		Modify();
		
		SkeletalMeshName = InValue.ToString();
		PinEditableNameChangedDelegate.Broadcast(Pin, InValue);
	}
}


void UCONodeSkeletalMeshObjectMake::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	Super::BackwardsCompatibleFixup(CustomizableObjectCustomVersion);
	
	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::CopySKMComponentNameToMakeSKMNode)
	{
		const UEdGraphPin* OutputPin = PassthroughSkeletalMeshPin.Get();
		check(OutputPin);
		
		// Only proceed if the output pin is connected to a Skeletal Mesh component node
		if (const UEdGraphPin* ConnectedPin = FollowOutputPin(*OutputPin))
		{
			const UEdGraphNode* OwningNode = ConnectedPin->GetOwningNode();
			if (const UCustomizableObjectNodeComponent* SkeletalMeshComponentNode = Cast<UCustomizableObjectNodeComponent>(OwningNode))
			{
				const UEdGraphPin* MeshNamePinPtr = MeshNamePin.Get();
				check(MeshNamePinPtr);
				
				// The name to be used as an override for the skeletal mesh name
				const FString ComponentName = SkeletalMeshComponentNode->GetComponentName(nullptr).ToString();
				
				const UEdGraphPin* ConnectedNamePin = FollowInputPin(*MeshNamePinPtr);

				// Set the name stored in the local property if no node is found to be connected to the string input pin
				if (!ConnectedNamePin)
				{
					SkeletalMeshName = ComponentName;
				}
				// Set the name in the connected node if that node can be resolved to a UCustomizableObjectNodeStaticString
				else
				{
					if (UCustomizableObjectNodeStaticString* StringNode = Cast<UCustomizableObjectNodeStaticString>(ConnectedNamePin->GetOwningNode()))
					{
						StringNode->Value = ComponentName;
					}
				}
			}
		}
	}

	else if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::SkeletalMeshObjectMakeAddPostProcessAnimBPPin)
	{
		PostProcessAnimBPPin_DEPRECATED = CustomCreatePin(EEdGraphPinDirection::EGPD_Input, UEdGraphSchema_CustomizableObject::PC_AnimClass, TEXT("Post Process Anim Blueprint"), LOCTEXT("PostProcessAnimBP", "Post Process Anim Blueprint"));
	}

	else if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::MoveSkeletalMeshSettingsToSkeletalMeshObjectMakeNode)
	{
		if (const UCONodeComponentSkeletalMesh* ComponentNode = GraphTraversal::BackwardsCompatible::FindLinkedComponentSkeletalMesh(*this))
		{
			if (const USkeletalMesh* ReferenceSkeletalMesh = ComponentNode->ReferenceSkeletalMesh)
			{
				PhysicsAsset = ReferenceSkeletalMesh->GetPhysicsAsset();
				ShadowPhysicsAsset = ReferenceSkeletalMesh->GetShadowPhysicsAsset();
				bEnablePerPolyCollision = ReferenceSkeletalMesh->GetEnablePerPolyCollision();
			}
		}
		else
		{
			UE_LOGF(LogMutable, Warning, "Backwards compatible code could not fixup the Skeletal Mesh settings of node %ls in object %ls. No Skeletal Mesh Component node is connected to it.", *GetName(), *GetOutermost()->GetName());
		}
	}

	else if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::SkeletalMeshObjectMakeLODSettingsAsset)
	{
		// Nodes inside a macro graph have no owning Customizable Object to parent the new asset to.
		if (UCustomizableObject* CustomizableObject = GraphTraversal::GetObject(*this))
		{
			if (UCustomizableObject* RootCustomizableObject = GraphTraversal::GetRootObject(CustomizableObject))
			{
				if (CustomizableObject == RootCustomizableObject)
				{
					LODSettings_V2 = NewObject<USkeletalMeshLODSettings>(RootCustomizableObject);

					if (const UCONodeComponentSkeletalMesh* ComponentNode = GraphTraversal::BackwardsCompatible::FindLinkedComponentSkeletalMesh(*this))
					{
						if (USkeletalMesh* ReferenceSkeletalMesh = ComponentNode->ReferenceSkeletalMesh)
						{
							LODSettings_V2->SetLODSettingsFromMesh(ReferenceSkeletalMesh);
						}
					}
					else
					{
						UE_LOGF(LogMutable, Warning, "Backwards compatible code could not seed the LODSettings of node %ls in object %ls from a reference mesh. No Skeletal Mesh Component node is connected to it.", *GetName(), *GetOutermost()->GetName());
					}

					// What this node authored takes precedence over the reference mesh.
					SkeletalMeshLODSettingsAccess::MinLod(*LODSettings_V2) = LODSettings_DEPRECATED.MinLOD;
					SkeletalMeshLODSettingsAccess::MinQualityLevelLod(*LODSettings_V2) = LODSettings_DEPRECATED.MinQualityLevelLOD;
					SkeletalMeshLODSettingsAccess::OverrideLODStreamingSettings(*LODSettings_V2) = LODSettings_DEPRECATED.bOverrideLODStreamingSettings;
					SkeletalMeshLODSettingsAccess::SupportLODStreaming(*LODSettings_V2) = LODSettings_DEPRECATED.bEnableLODStreaming;
					SkeletalMeshLODSettingsAccess::MaxNumStreamedLODs(*LODSettings_V2) = LODSettings_DEPRECATED.NumMaxStreamedLODs;
				}
				else
				{
					UE_LOGF(LogMutable, Warning, "Backwards compatible code could not create LODSettings for node %ls in %ls.", *GetName(), *CustomizableObject->GetName());
				}
			}
			else
			{
				UE_LOGF(LogMutable, Warning, "Backwards compatible code could not create LODSettings for node %ls in object %ls. Node does not belong to a root Customizable Object.", *GetName(), *GetOutermost()->GetName());
			}
		}
		else
		{
			UE_LOGF(LogMutable, Warning, "Backwards compatible code could not create LODSettings for node %ls in object %ls. Node does not belong to a Customizable Object.", *GetName(), *GetOutermost()->GetName());
		}
	}

	else if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::MoveSkeletonToSkeletalMeshDependencies)
	{
		LODInfo.SetNum(NumLODs);

		if (const UCONodeComponentSkeletalMesh* ComponentNode = GraphTraversal::BackwardsCompatible::FindLinkedComponentSkeletalMesh(*this))
		{
			if (const USkeletalMesh* ReferenceSkeletalMesh = ComponentNode->ReferenceSkeletalMesh)
			{
				Skeleton = ReferenceSkeletalMesh->GetSkeleton();

				for (int32 LODIndex = 0; LODIndex < LODInfo.Num(); ++LODIndex)
				{
					if (const FSkeletalMeshLODInfo* ReferenceLODInfo = ReferenceSkeletalMesh->GetLODInfo(LODIndex))
					{
						LODInfo[LODIndex].bAllowCPUAccess = ReferenceLODInfo->bAllowCPUAccess;
						LODInfo[LODIndex].bSupportUniformlyDistributedSampling = ReferenceLODInfo->bSupportUniformlyDistributedSampling;
					}
				}
			}
		}
		else
		{
			UE_LOGF(LogMutable, Warning, "Backwards compatible code could not fixup the Skeleton and LOD info of node %ls in object %ls. No Skeletal Mesh Component node is connected to it.", *GetName(), *GetOutermost()->GetName());
		}
	}
	
	else if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::MovedSkeletalMeshObjectMakePostProcessAnimBlueprintPin)
	{
		// The Skeletal Mesh Component nodes this node feeds take the pin's Anim Class: as this pin was, theirs is applied after the
		// merges. If this node also feeds other nodes (switches, conditionals, macros, Expose Pin nodes) and the skeletal mesh pin is
		// connected, a Skeletal Mesh Modify node takes it for the components behind them. Without a mesh there is nothing to modify.
		// Pins are only followed through reroutes, never through Expose and External Pin nodes into other objects, which may have
		// already run their fixups.
		UEdGraphPin* PostProcessAnimBPPin = PostProcessAnimBPPin_DEPRECATED.Get();
		check(PostProcessAnimBPPin);

		const TArray<UEdGraphPin*> AnimClassPins = GraphTraversal::BackwardsCompatible::FollowPinArrayThroughReroutes(*PostProcessAnimBPPin);
		check(AnimClassPins.Num() <= 1);

		if (!AnimClassPins.IsEmpty())
		{
			UEdGraphPin* AnimClassPin = AnimClassPins[0];

			const UEdGraphPin* OutputPin = PassthroughSkeletalMeshPin.Get();
			check(OutputPin);

			bool bFeedsOtherNodes = false;
			for (const UEdGraphPin* ConnectedPin : GraphTraversal::BackwardsCompatible::FollowPinArrayThroughReroutes(*OutputPin))
			{
				if (const UCONodeComponentSkeletalMesh* ComponentNode = Cast<UCONodeComponentSkeletalMesh>(ConnectedPin->GetOwningNode()))
				{
					UEdGraphPin* ComponentPostProcessAnimBPPin = ComponentNode->PostProcessAnimBPPin.Get();
					check(ComponentPostProcessAnimBPPin);
					ComponentPostProcessAnimBPPin->MakeLinkTo(AnimClassPin, false);
				}
				else
				{
					bFeedsOtherNodes = true;
				}
			}

			UEdGraphPin* InputSkeletalMeshPin = SkeletalMeshPin.Get();
			check(InputSkeletalMeshPin);
			check(InputSkeletalMeshPin->LinkedTo.Num() <= 1);

			if (bFeedsOtherNodes && !InputSkeletalMeshPin->LinkedTo.IsEmpty())
			{
				UEdGraph* Graph = GetGraph();
				check(Graph);

				// Spawn the Skeletal Mesh Modify node upstream of this node (to its left).
				const FVector2D ModifyNodePosition = FVector2D(GetNodePosX() - 350, GetNodePosY());
				UCONodeSkeletalMeshModify* ModifyNode =
					CastChecked<UCONodeSkeletalMeshModify>(FCustomizableObjectSchemaAction_NewNode::CreateNode(Graph, nullptr, ModifyNodePosition, Cast<UEdGraphNode>(NewObject<UCONodeSkeletalMeshModify>())));

				// The Modify node takes the skeletal mesh this node was using.
				{
					UEdGraphPin* ModifyInputSkeletalMeshPin = ModifyNode->MutableSkeletalMeshInputPin.Get();
					check(ModifyInputSkeletalMeshPin);
					ModifyInputSkeletalMeshPin->MakeLinkTo(InputSkeletalMeshPin->LinkedTo[0], false);
					InputSkeletalMeshPin->BreakAllPinLinks(false, false);
				}

				// The Modify node takes the Anim Class this node was using.
				{
					UEdGraphPin* ModifyPostProcessAnimBPPin = ModifyNode->PostProcessAnimBPPin.Get();
					check(ModifyPostProcessAnimBPPin);
					ModifyPostProcessAnimBPPin->MakeLinkTo(AnimClassPin, false);
				}

				// This node now takes the modified skeletal mesh.
				{
					UEdGraphPin* ModifyOutputSkeletalMeshPin = ModifyNode->MutableSkeletalMeshOutputPin.Get();
					check(ModifyOutputSkeletalMeshPin);
					InputSkeletalMeshPin->MakeLinkTo(ModifyOutputSkeletalMeshPin, false);
				}

				Graph->NotifyNodeChanged(ModifyNode);
			}
			else if (bFeedsOtherNodes)
			{
				UE_LOGF(LogMutable, Warning, "Backwards compatible code could not move the Post Process Anim Blueprint of node %ls in object %ls to the components behind its switches, conditionals, macros or Expose Pin nodes: its Skeletal Mesh pin is not connected. Connect the Anim Class to those components manually.", *GetName(), *GetOutermost()->GetName());
			}
		}

		CustomRemovePin(*PostProcessAnimBPPin);
	}
}


const UCONodeSkeletalMeshMake_V2* UCONodeSkeletalMeshObjectMake::GetConnectedMutableSkeletalMeshMakeNode(
	TArray<const UCustomizableObjectNodeMacroInstance*>& MacroContext) const
{
	if (const UEdGraphPin* MeshPin = SkeletalMeshPin.Get())
	{
		if (const UEdGraphPin* LinkedPin = FollowInputPin(*MeshPin))
		{
			const UEdGraphPin* SkeletalMeshMakeOutputPin = GraphTraversal::FindIOPinSourceThroughMacroContext(*LinkedPin, &MacroContext);

			if (const UCONodeSkeletalMeshMake_V2* MutableMakeNode = SkeletalMeshMakeOutputPin ? Cast<UCONodeSkeletalMeshMake_V2>(SkeletalMeshMakeOutputPin->GetOwningNode()) : nullptr)
			{
				return MutableMakeNode;
			}
		}
	}
	
	return nullptr;
}


FString UCONodeSkeletalMeshObjectMake::GetSkeletalMeshName(TArray<const UCustomizableObjectNodeMacroInstance*>* MacroContext) const
{
	if (const UEdGraphPin* NamePin = MeshNamePin.Get())
	{
		if (const UEdGraphPin* LinkedPin = FollowInputPin(*NamePin))
		{
			const UEdGraphPin* StringPin = GraphTraversal::FindIOPinSourceThroughMacroContext(*LinkedPin, MacroContext);
			if (const UCustomizableObjectNodeStaticString* StringNode = StringPin ? Cast<UCustomizableObjectNodeStaticString>(StringPin->GetOwningNode()) : nullptr)
			{
				return StringNode->Value;
			}
		}
	}

	return SkeletalMeshName;
}

#undef LOCTEXT_NAMESPACE
