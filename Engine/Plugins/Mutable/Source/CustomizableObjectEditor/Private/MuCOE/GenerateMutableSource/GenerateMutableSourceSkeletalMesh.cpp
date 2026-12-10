// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GenerateMutableSourceSkeletalMesh.h"

#include "GenerateMutableSource.h"
#include "GenerateMutableSourceAnimClass.h"
#include "GenerateMutableSourceFloat.h"
#include "GenerateMutableSourcePrimitive.h"
#include "GenerateMutableSourceBool.h"
#include "GenerateMutableSourceMacro.h"
#include "GenerateMutableSourceMaterial.h"
#include "GenerateMutableSourceSurface.h"
#include "GenerateMutableSourceTransform.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/GraphTraversal.h"
#include "MuCOE/Nodes/CONodeSkeletalMeshClampLODs.h"
#include "MuCOE/Nodes/CONodeSkeletalMeshCollapseMeshSections.h"
#include "MuCOE/Nodes/CONodeSkeletalMeshRemapUVs.h"
#include "MuCOE/Nodes/CONodeSkeletalMeshBakeSkinWeightProfile.h"
#include "MuCOE/Nodes/CONodeSkeletalMeshMerge.h"
#include "MuCOE/Nodes/CONodeSkeletalMeshModify.h"
#include "MuCOE/Nodes/CONodeSkeletalMeshMorph.h"
#include "MuCOE/Nodes/CONodeSkeletalMeshReshape.h"
#include "MuCOE/Nodes/CONodeSkeletalMeshTransformWithBone.h"
#include "MuCOE/Nodes/CONodeSwitch.h"
#include "MuT/NodeSkeletalMeshSwitch.h"
#include "MuT/NodeSkeletalMeshConditional.h"
#include "MuT/NodeSkeletalMeshTransform.h"
#include "MuT/NodeSkeletalMeshVariation.h"
#include "MuCOE/Nodes/CONodeSkeletalMeshVariation.h"
#include "MuCOE/Nodes/CustomizableObjectNodeSkeletalMesh.h"

#include "GenerateMutableSourceSkeletalMeshObject.h"
#include "MuCOE/Nodes/CONodeClipSkeletalMeshWithPrimitive.h"
#include "MuCOE/Nodes/CONodeClipSkeletalMeshWithSkeletalMesh.h"
#include "MuCOE/Nodes/CONodeConditional.h"
#include "MuCOE/Nodes/CONodeSkeletalMeshMake_V2.h"
#include "MuCOE/Nodes/CustomizableObjectNodeSkeletalMeshParameter.h"
#include "MuR/MutableTrace.h"
#include "MuR/Operations.h"
#include "MuT/NodeSkeletalMeshConvert.h"
#include "MuT/NodeSkeletalMeshClampLODs.h"
#include "MuT/NodeSkeletalMeshClipWithPrimitive.h"
#include "MuT/NodeSkeletalMeshClipWithSkeletalMesh.h"
#include "MuT/NodeSkeletalMeshCollapseMeshSections.h"
#include "MuT/NodeSkeletalMeshRemapUVs.h"
#include "MuT/NodeSkeletalMeshBakeSkinWeightProfile.h"
#include "MuT/NodeSkeletalMeshMerge.h"
#include "MuT/NodeSkeletalMeshModify.h"
#include "MuT/NodeSkeletalMeshMorph.h"
#include "MuT/NodeSkeletalMeshNew.h"
#include "MuT/NodeSkeletalMeshReshape.h"
#include "MuT/NodeSkeletalMeshTransformWithBone.h"

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


namespace UE::Mutable::Private
{
	Ptr<NodeSkeletalMeshNew> GenerateMutableSourceSkeletalMeshNew(const UCONodeSkeletalMeshMake_V2& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		// Restore the caller's LOD context on exit: this node can be generated inside another mesh's LOD loop (e.g. through a Skeletal Mesh Break).
		TGuardValue<uint8> CurrentLODGuard(GenerationContext.CurrentLOD, GenerationContext.CurrentLOD);
		TGuardValue<uint8> FromLODGuard(GenerationContext.FromLOD, GenerationContext.FromLOD);

		Ptr<NodeSkeletalMeshNew> SkeletalMeshNode = new NodeSkeletalMeshNew();

		// Overlay Material
		const UEdGraphPin* OverlayMaterialPin = Node.OverlayMaterialPin.Get();
		check(OverlayMaterialPin);
		if (const UEdGraphPin* MaterialNodePin = FollowInputPin(*OverlayMaterialPin))
		{
			FGenerationMaterialOptions MaterialGenerationOptions;
			SkeletalMeshNode->OverlayMaterial = GenerateMutableSourceMaterial(MaterialNodePin, GenerationContext, MaterialGenerationOptions);
		}
		
		// Overlay Material Max Draw distance
		const UEdGraphPin* OverlayMaterialMaxDrawDistancePin = Node.OverlayMaterialMaxDrawDistancePin.Get();
		check(OverlayMaterialMaxDrawDistancePin);
		if (const UEdGraphPin* FloatNodePin = FollowInputPin(*OverlayMaterialMaxDrawDistancePin))
		{
			SkeletalMeshNode->OverlayMaterialMaxDrawDistance = GenerateMutableSourceFloat(FloatNodePin, GenerationContext);
		}
		
		// Post Process Anim Blueprint
		const UEdGraphPin* PostProcessAnimBPPin = Node.PostProcessAnimBPPin.Get();
		check(PostProcessAnimBPPin);
		if (const UEdGraphPin* ConnectedPostProcessAnimBPPin = FollowInputPin(*PostProcessAnimBPPin))
		{
			SkeletalMeshNode->PostProcessAnimClass = GenerateMutableSourceAnimClass(ConnectedPostProcessAnimBPPin, GenerationContext);
		}

		// LOD Pins
		
		const TArray<FEdGraphPinReference>& LODPins = Node.LODPins;
		
		const uint8 NumLODs = FMath::Min(Options.NumLODs, LODPins.Num());
		
		SkeletalMeshNode->LODs.SetNum(NumLODs);
		
		for (int32 CurrentLOD = Options.FirstLODAvailable; CurrentLOD < NumLODs; ++CurrentLOD)
		{
			GenerationContext.CurrentLOD = CurrentLOD;

			Ptr<NodeLOD> LODNode = new NodeLOD();
			LODNode->SetMessageContext(&Node);

			SkeletalMeshNode->LODs[CurrentLOD] = LODNode;
			
			// Generate all relevant LODs for this object up until the current LODIndex.
			for (int32 LODIndex = 0; LODIndex <= CurrentLOD; ++LODIndex)
			{
				if (!LODPins.IsValidIndex(LODIndex))
				{
					continue;
				}
				
				const UEdGraphPin* LODPin = LODPins[LODIndex].Get();
				check(LODPin);
				
				GenerationContext.FromLOD = LODIndex;

				for (UEdGraphPin* const ChildNodePin : FollowInputPinArray(*LODPin))
				{
					Ptr<NodeSurface> SurfaceNode = GenerateMutableSourceSurface(ChildNodePin, GenerationContext);
					LODNode->Surfaces.Add(SurfaceNode);
				}
			}
		}

		return SkeletalMeshNode;
	}

	
	Ptr<NodeSkeletalMeshMerge> GenerateMutableSourceSkeletalMeshMerge(const UCONodeSkeletalMeshMerge& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		Ptr<NodeSkeletalMeshMerge> Result = new NodeSkeletalMeshMerge();
		
		const UEdGraphPin* BaseMeshPin = Node.BaseSkeletalMeshPin.Get();
		check(BaseMeshPin);
		if (const UEdGraphPin* ConnectedBaseMeshPin = FollowInputPin(*BaseMeshPin))
		{
			Result->BaseSkeletalMesh = GenerateMutableSourceSkeletalMesh(ConnectedBaseMeshPin, GenerationContext, Options);
		}
		else
		{
			const FText Message = LOCTEXT("CONodeSkeletalMeshMerge_BaseMeshConnectionNotFoundWarning","No connections could be found to the Base Skeletal Mesh input pin.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
		}
		
		const UEdGraphPin* ToAddMeshPin = Node.ToAddSkeletalMeshPin.Get();
		check(ToAddMeshPin);
		if (const UEdGraphPin* ConnectedToAddMeshPin = FollowInputPin(*ToAddMeshPin))
		{
			Result->ToAddSkeletalMesh = GenerateMutableSourceSkeletalMesh(ConnectedToAddMeshPin, GenerationContext, Options);
		}
		else
		{
			const FText Message = LOCTEXT("CONodeSkeletalMeshMerge_ToAddMeshConnectionNotFoundWarning","No connections could be found to the To Add Skeletal Mesh input pin.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
		}

		Result->bBakeAddedOverlayMaterial = Node.bPreserveOverlays;

		return Result;
	}

	
	Ptr<NodeSkeletalMeshModify> GenerateMutableSourceSkeletalMeshModify(const UCONodeSkeletalMeshModify& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		Ptr<NodeSkeletalMeshModify> Result = new NodeSkeletalMeshModify();
				
		const UEdGraphPin* BaseSkeletalMeshPin = Node.MutableSkeletalMeshInputPin.Get();
		check(BaseSkeletalMeshPin);
		if (const UEdGraphPin* ConnectedBaseSkeletalMeshPin = FollowInputPin(*BaseSkeletalMeshPin))
		{
			Result->SkeletalMesh = GenerateMutableSourceSkeletalMesh(ConnectedBaseSkeletalMeshPin, GenerationContext, Options);
		}
		else
		{
			const FText Message = LOCTEXT("MutableSkeletalMeshModify_MissingSkeletalMeshConnection","Missing Skeletal Mesh Connection. Modify Skeletal Mesh Nodes requires a Skeletal Mesh.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
			return Result;
		}

		// Overlay material of the mesh. An unconnected pin leaves it unchanged.
		{
			const UEdGraphPin* OverlayMaterialPin = Node.OverlayMaterialPin.Get();
			check(OverlayMaterialPin);

			if (const UEdGraphPin* ConnectedOverlayMaterialPin = FollowInputPin(*OverlayMaterialPin))
			{
				Result->OverlayMaterial = GenerateMutableSourceMaterial(ConnectedOverlayMaterialPin, GenerationContext, FGenerationMaterialOptions());
			}
		}
		
		for (const FCONodeSkeletalMeshModifySlotPinPair& MaterialSlotEntry : Node.MaterialSlotPinPairs)
		{
			// An unconnected material pin leaves that material of the slot unchanged. A group with no connection does nothing.
			const UEdGraphPin* MaterialSlotPin = MaterialSlotEntry.SlotMaterialPin.Get();
			const UEdGraphPin* OverlayMaterialSlotPin = MaterialSlotEntry.SlotOverlayMaterialPin.Get();
			check(MaterialSlotPin && OverlayMaterialSlotPin);

			const UEdGraphPin* MaterialPin = FollowInputPin(*MaterialSlotPin);
			const UEdGraphPin* OverlayMaterialPin = FollowInputPin(*OverlayMaterialSlotPin);
			if (!MaterialPin && !OverlayMaterialPin)
			{
				const FText Message = LOCTEXT("MutableSkeletalMeshModify_SlotWithoutMaterials", "Material Slot with neither a Material nor an Overlay Material connected. It does nothing.");
				GenerationContext.Log(Message, &Node, EMessageSeverity::Info);
				continue;
			}

			NodeSkeletalMeshModify::FSlotMaterial Slot;
			Slot.SlotName = Node.GetTargetSlotName(MaterialSlotEntry, GenerationContext);
			Slot.SlotIndex = Node.GetTargetSlotIndex(MaterialSlotEntry, GenerationContext);
			
			const bool bDuplicate = Result->SlotMaterials.ContainsByPredicate(
				[&Slot](const NodeSkeletalMeshModify::FSlotMaterial& Existing)
				{
					return Existing.SlotName == Slot.SlotName && Existing.SlotIndex == Slot.SlotIndex;
				});
		
			if (bDuplicate)
			{
				if (Node.IsTargetByIndex(MaterialSlotEntry))
				{
					const FText Message = FText::Format(LOCTEXT("MutableSkeletalMeshModify_SlotIndexAlreadyDefined", "Target Slot Index '{0}' was defined multiple times. Only one of the entries will be used."), FText::AsNumber(Slot.SlotIndex));
					GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
				}
				else
				{
					const FText Message = FText::Format(LOCTEXT("MutableSkeletalMeshModify_SlotNameAlreadyDefined", "Target Slot Name '{0}' was defined multiple times. Only one of the entries will be used."), FText::FromName(Slot.SlotName));
					GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
				}
			}
		
			if (MaterialPin)
			{
				Slot.Material = GenerateMutableSourceMaterial(MaterialPin, GenerationContext, FGenerationMaterialOptions());
			}

			if (OverlayMaterialPin)
			{
				Slot.OverlayMaterial = GenerateMutableSourceMaterial(OverlayMaterialPin, GenerationContext, FGenerationMaterialOptions());
			}
		
			Result->SlotMaterials.Add(MoveTemp(Slot));
		}
		
		// Post Process Anim Blueprint
		const UEdGraphPin* PostProcessAnimBPPin = Node.PostProcessAnimBPPin.Get();
		check(PostProcessAnimBPPin);
		if (const UEdGraphPin* ConnectedPostProcessAnimBPPin = FollowInputPin(*PostProcessAnimBPPin))
		{
			Result->PostProcessAnimClass = GenerateMutableSourceAnimClass(ConnectedPostProcessAnimBPPin, GenerationContext);
		}

		return Result;
	}


	Ptr<NodeSkeletalMeshMorph> GenerateMutableSourceSkeletalMeshMorph(const UCONodeSkeletalMeshMorph& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		Ptr<NodeSkeletalMeshMorph> Result = new NodeSkeletalMeshMorph();

		// Base Skeletal Mesh
		const UEdGraphPin* InputSkeletalMeshPin = Node.MeshPinReference.Get();
		check(InputSkeletalMeshPin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*InputSkeletalMeshPin))
		{
			Result->Base = GenerateMutableSourceSkeletalMesh(ConnectedPin, GenerationContext, Options);
		}
		else
		{
			const FText Message = LOCTEXT("MutableSkeletalMeshMorph_MissingSkeletalMeshConnection","Missing Skeletal Mesh Connection. Morph Skeletal Mesh Nodes requires a Skeletal Mesh.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
			return Result;
		}
		
		// Target morph name
		Result->Name = Node.GetMorphTargetName(GenerationContext);
		
		// Target morph factor
		const UEdGraphPin* MorphFactorPin = Node.MorphFactorPinReference.Get();
		check(MorphFactorPin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*MorphFactorPin))
		{
			Result->Factor = GenerateMutableSourceFloat(ConnectedPin, GenerationContext);
		}
		else
		{
			const FText Message = LOCTEXT("MutableSkeletalMeshMorph_MissingFactorConnection","Missing Morph Factor Connection. Morph Skeletal Mesh Nodes requires a factor to be used as the value for the morph.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
		}

		return Result;
	}


	Ptr<NodeSkeletalMeshReshape> GenerateMutableSourceSkeletalMeshReshape(const UCONodeSkeletalMeshReshape& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		Ptr<NodeSkeletalMeshReshape> Result = new NodeSkeletalMeshReshape();

		// Base skeletal mesh
		const UEdGraphPin* BasePin = Node.BasePinReference.Get();
		check(BasePin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*BasePin))
		{
			Result->Base = GenerateMutableSourceSkeletalMesh(ConnectedPin, GenerationContext, Options);
		}
		else
		{
			const FText Message = LOCTEXT("MutableSkeletalMeshReshape_MissingBaseConnection", "Missing Base connection. Skeletal Mesh Reshape requires a base skeletal mesh.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
		}

		// Base shape
		const UEdGraphPin* BaseShapePin = Node.BaseShapePinReference.Get();
		check(BaseShapePin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*BaseShapePin))
		{
			Result->BaseShape = GenerateMutableSourceSkeletalMesh(ConnectedPin, GenerationContext, Options);
		}
		else
		{
			const FText Message = LOCTEXT("MutableSkeletalMeshReshape_MissingBaseShapeConnection", "Missing Base Shape connection. Skeletal Mesh Reshape requires a base shape skeletal mesh.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
		}

		// Target shape
		const UEdGraphPin* TargetShapePin = Node.TargetShapePinReference.Get();
		check(TargetShapePin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*TargetShapePin))
		{
			Result->TargetShape = GenerateMutableSourceSkeletalMesh(ConnectedPin, GenerationContext, Options);
		}
		else
		{
			const FText Message = LOCTEXT("MutableSkeletalMeshReshape_MissingTargetShapeConnection", "Missing Target Shape connection. Skeletal Mesh Reshape requires a target shape skeletal mesh.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
		}

		Result->bReshapeVertices = Node.bReshapeVertices;
		Result->bRecomputeNormals = Node.bRecomputeNormals;
		Result->bApplyLaplacian = Node.bApplyLaplacianSmoothing;
		Result->bReshapeSkeleton = Node.bReshapePose;
		Result->bReshapePhysicsVolumes = Node.bReshapePhysics;

		EMeshReshapeVertexColorChannelUsage ChannelUsages[4] =
		{
			Node.VertexColorUsage.R,
			Node.VertexColorUsage.G,
			Node.VertexColorUsage.B,
			Node.VertexColorUsage.A
		};

		{
			int32 MaskWeightChannelNum = 0;
			for (int32 I = 0; I < 4; ++I)
			{
				if (ChannelUsages[I] == EMeshReshapeVertexColorChannelUsage::MaskWeight)
				{
					++MaskWeightChannelNum;
				}
			}

			if (MaskWeightChannelNum > 1)
			{
				for (int32 I = 0; I < 4; ++I)
				{
					if (ChannelUsages[I] == EMeshReshapeVertexColorChannelUsage::MaskWeight)
					{
						ChannelUsages[I] = EMeshReshapeVertexColorChannelUsage::None;
					}
				}

				const FText Message = LOCTEXT("MutableSkeletalMeshReshape_MultipleMaskWeights", "Only one color channel with mask weight usage is allowed. All mask weight usages disabled.");
				GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
			}
		}

		auto ConvertColorUsage = [](EMeshReshapeVertexColorChannelUsage Usage) -> EVertexColorUsage
		{
			switch (Usage)
			{
			case EMeshReshapeVertexColorChannelUsage::None:           return EVertexColorUsage::None;
			case EMeshReshapeVertexColorChannelUsage::RigidClusterId: return EVertexColorUsage::ReshapeClusterId;
			case EMeshReshapeVertexColorChannelUsage::MaskWeight:     return EVertexColorUsage::ReshapeMaskWeight;
			default: check(false); return EVertexColorUsage::None;
			};
		};

		Result->ColorRChannelUsage = ConvertColorUsage(ChannelUsages[0]);
		Result->ColorGChannelUsage = ConvertColorUsage(ChannelUsages[1]);
		Result->ColorBChannelUsage = ConvertColorUsage(ChannelUsages[2]);
		Result->ColorAChannelUsage = ConvertColorUsage(ChannelUsages[3]);

		Result->bReshapeSkeletonInvertSelection = Node.SelectionMethod == EBoneDeformSelectionMethod::ALL_BUT_SELECTED;
		Result->bReshapePhysicsVolumesInvertSelection = Node.PhysicsSelectionMethod == EBoneDeformSelectionMethod::ALL_BUT_SELECTED;

		Result->BonesToDeform = Node.BonesToDeform;
		Result->PhysicsToDeform = Node.PhysicsBodiesToDeform;

		return Result;
	}


	Ptr<NodeSkeletalMeshSwitch> GenerateMutableSourceSkeletalMeshSwitch(UCONodeSwitch& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		Ptr<NodeSkeletalMeshSwitch> Result = new NodeSkeletalMeshSwitch();

		// Check Switch Parameter arity preconditions.
		const UEdGraphPin* SwitchParameter = Node.SwitchParameterPinReference.Get();
		check(SwitchParameter);
		if (const UEdGraphPin* EnumPin = FollowInputPin(*SwitchParameter))
		{
			const Ptr<NodeScalar> SwitchParam = GenerateMutableSourceFloat(EnumPin, GenerationContext);

			// Switch Param not generated
			if (!SwitchParam)
			{
				// Warn about a failure.
				const FText Message = LOCTEXT("FailedToGenerateSwitchParam", "Could not generate switch enum parameter. Please refresh the switch node and connect an enum.");
				GenerationContext.Log(Message, &Node);

				return Result;
			}

			if (SwitchParam->GetType() != UE::Mutable::Private::NodeScalarEnumParameter::GetStaticType())
			{
				const FText Message = LOCTEXT("WrongSwitchParamType", "Switch parameter of incorrect type.");
				GenerationContext.Log(Message, &Node);

				return Result;
			}

			{
				const UE::Mutable::Private::NodeScalarEnumParameter* EnumParameter = static_cast<UE::Mutable::Private::NodeScalarEnumParameter*>(SwitchParam.get());
				if (!DoOptionsMatchEnum(Node, *EnumParameter))
				{
					const FText Message = LOCTEXT("MismatchedSwitch", "Switch enum and switch node have different options. Please refresh the switch node to make sure the outcomes are labeled properly.");
					GenerationContext.Log(Message, &Node);
					Node.SetRefreshNodeWarning();
				}
			}
			
			const int32 NumSwitchOptions = Node.SwitchPins.Num();

			Result->Parameter = SwitchParam;
			Result->Options.SetNum(NumSwitchOptions);

			for (int32 SelectorIndex = 0; SelectorIndex < NumSwitchOptions; ++SelectorIndex)
			{
				const UEdGraphPin* SwitchPin = Node.SwitchPins[SelectorIndex].Get();
				check(SwitchPin);
				if (const UEdGraphPin* ConnectedPin = FollowInputPin(*SwitchPin))
				{
					const Ptr<NodeSkeletalMesh> ChildNode = GenerateMutableSourceSkeletalMesh(ConnectedPin, GenerationContext, Options);
					Result->Options[SelectorIndex] = ChildNode;
				}
			}

			return Result;
		}
		else
		{
			GenerationContext.Log(LOCTEXT("NoEnumParamInSwitch", "Switch nodes must have an enum switch parameter. Please connect an enum and refresh the switch node."), &Node);
			return Result;
		}
	}

	
	Ptr<NodeSkeletalMeshVariation> GenerateMutableSourceSkeletalMeshVariation(const UCONodeSkeletalMeshVariation& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		Ptr<NodeSkeletalMeshVariation> Result = new UE::Mutable::Private::NodeSkeletalMeshVariation();

		const UEdGraphPin* DefaultPin = Node.DefaultPin();
		check(DefaultPin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*DefaultPin))
		{
			if (Ptr<NodeSkeletalMesh> ChildNode = GenerateMutableSourceSkeletalMesh(ConnectedPin, GenerationContext, Options))
			{
				Result->DefaultSkeletalMesh = ChildNode;
			}
			else
			{
				GenerationContext.Log(LOCTEXT("MeshFailed", "Mesh generation failed."), &Node);
			}
		}

		const int32 NumVariations = Node.GetNumVariations();

		Result->Variations.SetNum(NumVariations);

		for (int32 VariationIndex = 0; VariationIndex < NumVariations; ++VariationIndex)
		{
			const UEdGraphPin* VariationPin = Node.VariationPin(VariationIndex);
			if (!VariationPin)
			{
				continue;
			}

			const FString VariationTag = Node.GetVariationTag(VariationIndex, &GenerationContext.MacroNodesStack);
			Result->Variations[VariationIndex].Tag = StringCast<ANSICHAR>(*VariationTag).Get();

			if (const UEdGraphPin* ConnectedPin = FollowInputPin(*VariationPin))
			{
				const Ptr<NodeSkeletalMesh> ChildNode = GenerateMutableSourceSkeletalMesh(ConnectedPin, GenerationContext, Options);
				Result->Variations[VariationIndex].SkeletalMesh = ChildNode;
			}
		}
		
		return Result;
	}

	
	Ptr<NodeSkeletalMeshConvert> GenerateMutableSourceSkeletalMeshParameter(const UCustomizableObjectNodeSkeletalMeshParameter& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		Ptr<NodeSkeletalMeshConvert> SkeletalMeshConvertNode = new NodeSkeletalMeshConvert();

		EMutableMeshConversionFlags ConversionFlags = GenerationContext.MeshGenerationFlags.Last();

		SkeletalMeshConvertNode->SkeletalMesh = GenerateMutableSourceSkeletalMeshObjectParameter(Node, GenerationContext);
		
		if (GenerationContext.CompilationContext->Options.bRealTimeMorphTargetsEnabled)
		{
			EnumAddFlags(ConversionFlags, EMutableMeshConversionFlags::AddMorphsAsRealTime); 
		}

		SkeletalMeshConvertNode->ConversionFlags = (uint8)ConversionFlags;

		return SkeletalMeshConvertNode;
	}
	
	Ptr<NodeSkeletalMeshConvert> GenerateMutableSourceSkeletalMeshReference(const UCustomizableObjectNodeSkeletalMesh& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		Ptr<NodeSkeletalMeshConvert> SkeletalMeshConvertNode = new NodeSkeletalMeshConvert();

		EMutableMeshConversionFlags ConversionFlags = GenerationContext.MeshGenerationFlags.Last();
		
		SkeletalMeshConvertNode->SkeletalMesh = GenerateMutableSourceSkeletalMeshObjectReference(Node, GenerationContext);
		
		if (GenerationContext.CompilationContext->Options.bRealTimeMorphTargetsEnabled)
		{
			EnumAddFlags(ConversionFlags, EMutableMeshConversionFlags::AddMorphsAsRealTime); 
		}

		SkeletalMeshConvertNode->ConversionFlags = (uint8)ConversionFlags;

		return SkeletalMeshConvertNode;
	}

	Ptr<NodeSkeletalMesh> GenerateMutableSourceSkeletalMeshBakeSkinWeightProfile(const UCONodeSkeletalMeshBakeSkinWeightProfile& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		// Source Skeletal Mesh
		Ptr<NodeSkeletalMesh> Result;

		const UEdGraphPin* SkeletalMeshPin = Node.SkeletalMeshPinReference.Get();
		check(SkeletalMeshPin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*SkeletalMeshPin))
		{
			Result = GenerateMutableSourceSkeletalMesh(ConnectedPin, GenerationContext, Options);
		}
		else
		{
			const FText Message = LOCTEXT("SkeletalMeshBakeSkinWeightProfile_MissingSkeletalMeshConnection", "Missing Skeletal Mesh Connection. Bake Skin Weight Profile nodes require a Skeletal Mesh.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
			return Result;
		}

		// Profile names. Each profile is baked by its own operation, chained in the order of the pins.
		const TArray<FName> ProfileNames = Node.GetProfileNames(GenerationContext);
		if (ProfileNames.IsEmpty())
		{
			const FText Message = LOCTEXT("SkeletalMeshBakeSkinWeightProfile_MissingProfileName", "Missing Skin Weight Profile name. No profile will be baked.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
		}

		for (const FName ProfileName : ProfileNames)
		{
			Ptr<NodeSkeletalMeshBakeSkinWeightProfile> BakeNode = new NodeSkeletalMeshBakeSkinWeightProfile();
			BakeNode->SetMessageContext(&Node);
			BakeNode->ProfileName = ProfileName;
			BakeNode->Source = Result;

			Result = BakeNode;
		}

		return Result;
	}


	Ptr<NodeSkeletalMeshTransformWithBone> GenerateMutableSkeletalMeshTransformWithBone(const UCONodeSkeletalMeshTransformWithBone& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		Ptr<NodeSkeletalMeshTransformWithBone> TransformNode = new NodeSkeletalMeshTransformWithBone();
		
		TransformNode->BoneName = FName(Node.BoneName);
		TransformNode->ThresholdFactor = Node.ThresholdFactor;
		TransformNode->bTransformBonePose = Node.bTransformBonePose;

		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*Node.SkeletalMeshPin.Get()))
		{
			TransformNode->Source = GenerateMutableSourceSkeletalMesh(ConnectedPin, GenerationContext, Options);
		}
		
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*Node.TransformPin.Get()))
		{
			TransformNode->MatrixNode = GenerateMutableSourceTransform(ConnectedPin, GenerationContext);
		}
		
		return TransformNode;
	}


	Ptr<NodeSkeletalMeshClipWithSkeletalMesh> GenerateMutableSourceSkeletalMeshClip(const UCONodeClipSkeletalMeshWithSkeletalMesh& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		Ptr<NodeSkeletalMeshClipWithSkeletalMesh> Result = new UE::Mutable::Private::NodeSkeletalMeshClipWithSkeletalMesh();

		// Base Mesh
		const UEdGraphPin* BaseSkeletalMeshPin = Node.BaseSkeletalMeshPin.Get();
		check(BaseSkeletalMeshPin);
		if (const UEdGraphPin* ConnectedSkeletalMeshPin = FollowInputPin(*BaseSkeletalMeshPin))
		{
			Result->SourceSkeletalMesh = GenerateMutableSourceSkeletalMesh(ConnectedSkeletalMeshPin, GenerationContext, Options);
		}
		else
		{
			const FText ErrorMsg = LOCTEXT("ClipSkeletalMeshWithSkeletalMesh_Base_Mesh_missing", "This node requires an input base skeletal mesh.");
			GenerationContext.Log(ErrorMsg, &Node, EMessageSeverity::Warning);
		}

		// Clipping mesh
		const UEdGraphPin* ClippingSkeletalMeshPin = Node.ClipSkeletalMeshPin.Get();
		check(ClippingSkeletalMeshPin);
		if (const UEdGraphPin* ConnectedSkeletalMeshPin = FollowInputPin(*ClippingSkeletalMeshPin))
		{
			constexpr EMutableMeshConversionFlags ClipMeshFlags =
				EMutableMeshConversionFlags::IgnoreSkinning |
				EMutableMeshConversionFlags::IgnorePhysics |
				EMutableMeshConversionFlags::IgnoreMorphs |
				EMutableMeshConversionFlags::IgnoreTexCoords |
				EMutableMeshConversionFlags::IgnoreAUD;
				
			GenerationContext.MeshGenerationFlags.Push(ClipMeshFlags);
			
			Ptr<NodeSkeletalMesh> ClipMesh = GenerateMutableSourceSkeletalMesh(ConnectedSkeletalMeshPin, GenerationContext, Options);

		 	if (const FMatrix Matrix = Node.Transform.ToMatrixWithScale(); Matrix != FMatrix::Identity)
			{
				UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeSkeletalMeshTransform> TransformSkeletalMesh = new UE::Mutable::Private::NodeSkeletalMeshTransform();
				TransformSkeletalMesh->Source = ClipMesh;
			 
				TransformSkeletalMesh->Transform = FMatrix44f(Matrix);
				ClipMesh = TransformSkeletalMesh;
			}

			Result->ClipSkeletalMesh = ClipMesh;
			
			GenerationContext.MeshGenerationFlags.Pop();
		}
		else
		{
			const FText ErrorMsg = LOCTEXT("ClipSkeletalMeshWithSkeletalMesh_Clipping_Mesh_missing", "This node requires an input clipping skeletal mesh.");
			GenerationContext.Log(ErrorMsg, &Node, EMessageSeverity::Warning);
		}

		Result->FaceCullStrategy = Node.FaceCullStrategy;

		return Result;
	}

	Ptr<NodeSkeletalMesh> GenerateMutableSourceSkeletalMeshClipWithPrimitive(const UCONodeClipSkeletalMeshWithPrimitive& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		Ptr<NodeSkeletalMeshClipWithPrimitive> Result = new NodeSkeletalMeshClipWithPrimitive();

		// Base Mesh
		const UEdGraphPin* BaseSkeletalMeshPin = Node.BaseSkeletalMeshPin.Get();
		check(BaseSkeletalMeshPin);
		if (const UEdGraphPin* ConnectedSkeletalMeshPin = FollowInputPin(*BaseSkeletalMeshPin))
		{
			Result->Source = GenerateMutableSourceSkeletalMesh(ConnectedSkeletalMeshPin, GenerationContext, Options);
		}
		else
		{
			const FText ErrorMsg = LOCTEXT("ClipSkeletalMeshWithPrimitive_Base_Mesh_missing", "This node requires an input base skeletal mesh.");
			GenerationContext.Log(ErrorMsg, &Node, EMessageSeverity::Warning);
		}

		// Clipping primitive
		const UEdGraphPin* ClipPrimitivePin = Node.ClipPrimitivePin.Get();
		check(ClipPrimitivePin);
		if (const UEdGraphPin* ConnectedPrimitivePin = FollowInputPin(*ClipPrimitivePin))
		{
			Result->ClipPrimitive = GenerateMutableSourcePrimitive(ConnectedPrimitivePin, GenerationContext);
		}
		else
		{
			const FText ErrorMsg = LOCTEXT("ClipSkeletalMeshWithPrimitive_Clipping_Primitive_missing", "This node requires an input clipping primitive.");
			GenerationContext.Log(ErrorMsg, &Node, EMessageSeverity::Warning);
		}

		Result->FaceCullStrategy = Node.FaceCullStrategy;

		return Result;
	}

	Ptr<NodeSkeletalMesh> GenerateMutableSourceSkeletalMeshClampLODs(const UCONodeSkeletalMeshClampLODs& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		Ptr<NodeSkeletalMeshClampLODs> Result = new NodeSkeletalMeshClampLODs();

		const UEdGraphPin* SkeletalMeshPin = Node.SkeletalMeshPin.Get();
		check(SkeletalMeshPin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*SkeletalMeshPin))
		{
			Result->Source = GenerateMutableSourceSkeletalMesh(ConnectedPin, GenerationContext, Options);
		}
		else
		{
			const FText Message = LOCTEXT("SkeletalMeshClampLODs_MissingSkeletalMeshConnection", "Missing Skeletal Mesh Connection. Clamp LODs nodes require a Skeletal Mesh.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
			return Result;
		}

		Result->MinLODIndex = static_cast<uint8>(FMath::Clamp(Node.MinLOD, 0, MUTABLE_MAX_LOD_INDEX));
		Result->MaxLODIndex = static_cast<uint8>(FMath::Clamp(Node.MaxLOD, 0, MUTABLE_MAX_LOD_INDEX));

		if (Result->MinLODIndex > Result->MaxLODIndex)
		{
			const FText Message = LOCTEXT("SkeletalMeshClampLODs_EmptyRange", "Min LOD is greater than Max LOD. The Clamp LODs node would discard all the LODs of the input Skeletal Mesh.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Error);
		}

		return Result;
	}


	Ptr<NodeSkeletalMesh> GenerateMutableSourceSkeletalMeshCollapseMeshSections(const UCONodeSkeletalMeshCollapseMeshSections& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		Ptr<NodeSkeletalMeshCollapseMeshSections> Result = new NodeSkeletalMeshCollapseMeshSections();

		const UEdGraphPin* SkeletalMeshPin = Node.SkeletalMeshPin.Get();
		check(SkeletalMeshPin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*SkeletalMeshPin))
		{
			Result->Source = GenerateMutableSourceSkeletalMesh(ConnectedPin, GenerationContext, Options);
		}
		else
		{
			const FText Message = LOCTEXT("SkeletalMeshCollapseMeshSections_MissingSkeletalMeshConnection", "Missing Skeletal Mesh Connection. Collapse Mesh Sections nodes require a Skeletal Mesh.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
		}

		return Result;
	}


	Ptr<NodeSkeletalMesh> GenerateMutableSourceSkeletalMeshRemapUVs(const UCONodeSkeletalMeshRemapUVs& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		Ptr<NodeSkeletalMeshRemapUVs> Result = new NodeSkeletalMeshRemapUVs();

		const UEdGraphPin* SkeletalMeshPin = Node.SkeletalMeshPin.Get();
		check(SkeletalMeshPin);
		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*SkeletalMeshPin))
		{
			Result->Source = GenerateMutableSourceSkeletalMesh(ConnectedPin, GenerationContext, Options);
		}
		else
		{
			const FText Message = LOCTEXT("SkeletalMeshRemapUVs_MissingSkeletalMeshConnection", "Missing Skeletal Mesh Connection. Remap UVs nodes require a Skeletal Mesh.");
			GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
			return Result;
		}

		const int32 UVSources[MUTABLE_MAX_UV_CHANNELS] = { Node.UV0Source, Node.UV1Source, Node.UV2Source, Node.UV3Source };
		for (int32 TargetIndex = 0; TargetIndex < MUTABLE_MAX_UV_CHANNELS; ++TargetIndex)
		{
			const int32 UVSource = UVSources[TargetIndex];
			if (UVSource < MUTABLE_REMAP_UVS_NONE || UVSource >= MUTABLE_MAX_UV_CHANNELS)
			{
				const FText Message = FText::Format(LOCTEXT("SkeletalMeshRemapUVs_InvalidSource", "UV{0} has an invalid source UV channel '{1}'. Valid values are -1 (set to zero) and 0 to {2}. UV{0} will be set to zero."),
					FText::AsNumber(TargetIndex), FText::AsNumber(UVSource), FText::AsNumber(MUTABLE_MAX_UV_CHANNELS - 1));
				GenerationContext.Log(Message, &Node, EMessageSeverity::Error);

				Result->UVSources[TargetIndex] = int8(MUTABLE_REMAP_UVS_NONE);
				continue;
			}

			Result->UVSources[TargetIndex] = int8(UVSource);
		}

		return Result;
	}


	Ptr<NodeSkeletalMesh> GenerateMutableSkeletalMeshConditional(const UCONodeConditional& Node, FMutableGraphGenerationContext& GenerationContext, FSourceSkeletalMeshOptions Options)
	{
		// Create a new compiled node that has:
		Ptr<NodeSkeletalMeshConditional> Result = new UE::Mutable::Private::NodeSkeletalMeshConditional();

		// Condition branch
		{
			UEdGraphPin* ConditionalInputPin = Node.ConditionPinReference.Get();
			check(ConditionalInputPin);
			if (const UEdGraphPin* OtherPin = FollowInputPin(*ConditionalInputPin))
			{
				Result->Condition = GenerateMutableSourceBool(OtherPin, GenerationContext);
			}
			else
			{
				const FText Message = LOCTEXT("SkeletalMeshConditional_MissingCondition", "Unable to generate Skeletal Mesh conditional node. Required Conditional connection not found.");
				GenerationContext.Log(Message, &Node, EMessageSeverity::Error);
			}
		}
		
		// True option
		{
			UEdGraphPin* TrueOptionPin = Node.TrueOptionPinReference.Get();
			check(TrueOptionPin);
			if (const UEdGraphPin* TruePin = FollowInputPin(*TrueOptionPin))
			{
				Result->True = GenerateMutableSourceSkeletalMesh(TruePin, GenerationContext, Options);
			}
		}
		
		// false option
		{
			UEdGraphPin* FalseOptionPin = Node.FalseOptionPinReference.Get();
			check(FalseOptionPin);
			if (const UEdGraphPin* FalsePin = FollowInputPin(*FalseOptionPin))
			{
				Result->False = GenerateMutableSourceSkeletalMesh(FalsePin, GenerationContext, Options);
			}
		}
		
		return Result;
	};

	Ptr<NodeSkeletalMesh> GenerateMutableSourceSkeletalMesh(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshOptions& Options)
	{
		MUTABLE_CPUPROFILER_SCOPE(GenerateMutableSourceSkeletalMesh);

		check(Pin)
		RETURN_ON_CYCLE(*Pin, GenerationContext)

		CheckNode(*Pin, GenerationContext);

		UCustomizableObjectNode* Node = CastChecked<UCustomizableObjectNode>(Pin->GetOwningNode());
		
		FGeneratedSourceSkeletalMeshKey Key;
		Key.Pin = Pin;
		Key.Options = Options;
		Key.MacroContext = GenerationContext.MacroNodesStack;

		bool bCacheNode = true;
		Ptr<NodeSkeletalMesh> Result;
		
		if (const FGeneratedSourceSkeletalMeshData* Generated = GenerationContext.GeneratedSourceSkeletalMesh.Find(Key))
		{
			return Generated->Node;
		}
	
		if (const UCONodeSkeletalMeshMake_V2* MutableSkeletalMeshNew = Cast<UCONodeSkeletalMeshMake_V2>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshNew(*MutableSkeletalMeshNew, GenerationContext, Options);
		}
		else if (const UCONodeSkeletalMeshMerge* SkeletalMeshMergeNode = Cast<UCONodeSkeletalMeshMerge>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshMerge(*SkeletalMeshMergeNode, GenerationContext, Options);
		}
		else if (const UCONodeSkeletalMeshModify* SkeletalMeshModifyNode = Cast<UCONodeSkeletalMeshModify>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshModify(*SkeletalMeshModifyNode, GenerationContext, Options);
		}
		else if (const UCONodeSkeletalMeshMorph* SkeletalMeshMorphNode = Cast<UCONodeSkeletalMeshMorph>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshMorph(*SkeletalMeshMorphNode, GenerationContext, Options);
		}
		else if (const UCONodeSkeletalMeshReshape* SkeletalMeshReshapeNode = Cast<UCONodeSkeletalMeshReshape>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshReshape(*SkeletalMeshReshapeNode, GenerationContext, Options);
		}
		else if (UCONodeSwitch* SkeletalMeshSwitchNode = CastSwitch(Node, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh))
		{
			Result = GenerateMutableSourceSkeletalMeshSwitch(*SkeletalMeshSwitchNode, GenerationContext, Options);
		}
		else if (UCONodeSkeletalMeshVariation* SkeletalMeshVariationNode = Cast<UCONodeSkeletalMeshVariation>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshVariation(*SkeletalMeshVariationNode, GenerationContext, Options);
		}
		else if (UCustomizableObjectNodeSkeletalMeshParameter* SkeletalMeshParameterNode = Cast<UCustomizableObjectNodeSkeletalMeshParameter>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshParameter(*SkeletalMeshParameterNode, GenerationContext, Options);
		}
		else if (UCustomizableObjectNodeSkeletalMesh* SkeletalMeshNode = Cast<UCustomizableObjectNodeSkeletalMesh>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshReference(*SkeletalMeshNode, GenerationContext, Options);
		}
		else if (UCONodeClipSkeletalMeshWithSkeletalMesh* SkeletalMeshClipNode = Cast<UCONodeClipSkeletalMeshWithSkeletalMesh>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshClip(*SkeletalMeshClipNode, GenerationContext, Options);
		}
		else if (UCONodeClipSkeletalMeshWithPrimitive* SkeletalMeshClipWithPrimitiveNode = Cast<UCONodeClipSkeletalMeshWithPrimitive>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshClipWithPrimitive(*SkeletalMeshClipWithPrimitiveNode, GenerationContext, Options);
		}
		else if (UCONodeSkeletalMeshClampLODs* SkeletalMeshClampLODsNode = Cast<UCONodeSkeletalMeshClampLODs>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshClampLODs(*SkeletalMeshClampLODsNode, GenerationContext, Options);
		}
		else if (UCONodeSkeletalMeshCollapseMeshSections* SkeletalMeshCollapseMeshSectionsNode = Cast<UCONodeSkeletalMeshCollapseMeshSections>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshCollapseMeshSections(*SkeletalMeshCollapseMeshSectionsNode, GenerationContext, Options);
		}
		else if (UCONodeSkeletalMeshRemapUVs* SkeletalMeshRemapUVsNode = Cast<UCONodeSkeletalMeshRemapUVs>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshRemapUVs(*SkeletalMeshRemapUVsNode, GenerationContext, Options);
		}
		else if (const UCONodeSkeletalMeshBakeSkinWeightProfile* SkeletalMeshBakeSkinWeightProfileNode = Cast<UCONodeSkeletalMeshBakeSkinWeightProfile>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshBakeSkinWeightProfile(*SkeletalMeshBakeSkinWeightProfileNode, GenerationContext, Options);
		}
		else if (UCONodeSkeletalMeshTransformWithBone* SkeletalMeshTransformWithBone = Cast<UCONodeSkeletalMeshTransformWithBone>(Node))
		{
			Result = GenerateMutableSkeletalMeshTransformWithBone(*SkeletalMeshTransformWithBone, GenerationContext, Options);
		}
		else if (UCONodeConditional* SkeletalMeshConditionalNode = CastConditional(Node, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh))
		{
			Result = GenerateMutableSkeletalMeshConditional(*SkeletalMeshConditionalNode, GenerationContext, Options);
		}
		else if (Cast<UCustomizableObjectNodeMacroInstance>(Node))
		{
			bCacheNode = false;
			
			Result = GenerateMutableSourceMacro<UE::Mutable::Private::NodeSkeletalMesh>(*Pin, GenerationContext, GenerateMutableSourceSkeletalMesh, Options);
		}
		else if (Cast<UCustomizableObjectNodeTunnel>(Node))
		{
			bCacheNode = false;
			
			Result = GenerateMutableSourceMacro<UE::Mutable::Private::NodeSkeletalMesh>(*Pin, GenerationContext, GenerateMutableSourceSkeletalMesh, Options);
		}

		else
		{
			GenerationContext.Log(LOCTEXT("UnimplementedNode", "Node type not implemented yet."), Node);
		}
		
		if (Result)
		{
			Result->SetMessageContext(Node);
		}

		if (bCacheNode)
		{
		FGeneratedSourceSkeletalMeshData Data;
		Data.Node = Result;
		
		GenerationContext.GeneratedSourceSkeletalMesh.Add(Key, Data);
		GenerationContext.GeneratedNodes.Add(Node);
		}

		return Result;
	}
}


#undef LOCTEXT_NAMESPACE
