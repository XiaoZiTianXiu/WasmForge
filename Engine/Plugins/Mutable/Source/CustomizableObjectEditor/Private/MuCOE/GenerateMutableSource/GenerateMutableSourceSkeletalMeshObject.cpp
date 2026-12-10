// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GenerateMutableSourceSkeletalMeshObject.h"

#include "GenerateMutableSource.h"
#include "GenerateMutableSourceSkeletalMesh.h"
#include "GenerateMutableSourceFloat.h"
#include "GenerateMutableSourceBool.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/GraphTraversal.h"
#include "MuCOE/SkeletalMeshLODSettingsAccess.h"
#include "MuCOE/Nodes/CONodeConditional.h"
#include "MuCOE/Nodes/CustomizableObjectNodeSkeletalMeshParameter.h"
#include "MuCOE/Nodes/CustomizableObjectNodeSkeletalMesh.h"
#include "MuCOE/Nodes/CONodeSwitch.h"
#include "MuR/MutableTrace.h"
#include "MuR/Operations.h"
#include "MuT/NodeSkeletalMeshObjectConvert.h"
#include "MuT/NodeSkeletalMeshObjectCast.h"
#include "MuT/NodeSkeletalMeshObjectParameter.h"
#include "MuT/NodeSkeletalMeshObjectReference.h"
#include "MuT/NodeSkeletalMeshObjectSwitch.h"
#include "MuT/NodeSkeletalMeshObjectConditional.h"
#include "GenerateMutableSourceMacro.h"
#include "Animation/Skeleton.h"
#include "PhysicsEngine/PhysicsAsset.h"

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


namespace UE::Mutable::Private
{
	Ptr<NodeSkeletalMeshObjectConvert> GenerateMutableSourceSkeletalMeshObjectConvert(const UCONodeSkeletalMeshObjectMake& Node, FMutableGraphGenerationContext& GenerationContext)
	{
		const FString PlatformName = GenerationContext.CompilationContext->Options.TargetPlatform->IniPlatformName();

		Ptr<NodeSkeletalMeshObjectConvert> Result = new NodeSkeletalMeshObjectConvert;

		// Clamping LODs to MUTABLE_MAX_LOD_COUNT
		const uint8 NumLODs = static_cast<uint8>(FMath::Min<int32>(Node.NumLODs, MUTABLE_MAX_LOD_COUNT));

		if (Node.NumLODs > NumLODs)
		{
			const FText Message = FText::Format(LOCTEXT("SkeletalMeshObjectMake_TooManyLODs", "The Skeletal Mesh Object Make node asks for {0} LODs, but Mutable can only generate {1}. The extra LODs will be discarded."),
				FText::AsNumber(Node.NumLODs), FText::AsNumber(NumLODs));
			GenerationContext.Log(Message, &Node, EMessageSeverity::Warning);
		}

		uint8 FirstLODResident = 0;

		FPerPlatformInt MinLODs;

		// The LOD settings asset is optional. Without one nothing is streamed and the platform LOD limits are left at 0.
		if (USkeletalMeshLODSettings* LODSettings = Node.LODSettings_V2)
		{
			// The asset is usually a subobject of the Customizable Object, and the graph owning it does not survive the
			// cook, so it has to be duplicated into a generated package to still be reachable at runtime.
			constexpr bool bDuplicate = true;
			Result->LODSettingsId = GenerationContext.CompilationContext->PassthroughObjectFactory.Add(*LODSettings, bDuplicate);

			// Find the streaming settings for the target platform
			if (SkeletalMeshLODSettingsAccess::OverrideLODStreamingSettings(*LODSettings))
			{
				if (SkeletalMeshLODSettingsAccess::SupportLODStreaming(*LODSettings).GetValueForPlatform(*PlatformName))
				{
					FirstLODResident = SkeletalMeshLODSettingsAccess::MaxNumStreamedLODs(*LODSettings).GetValueForPlatform(*PlatformName);
				}
			}

			MinLODs = SkeletalMeshLODSettingsAccess::MinLod(*LODSettings);
			Result->MinQualityLevelLODs = SkeletalMeshLODSettingsAccess::MinQualityLevelLod(*LODSettings);
		}

		FirstLODResident = FMath::Clamp(FirstLODResident, 0, NumLODs - 1);

		// Strip quality levels for cook and when compiling for a platform different than the running platform (debugger)
		if (GenerationContext.CompilationContext->Options.bIsCooking ||
			!GenerationContext.CompilationContext->Options.TargetPlatform->IsRunningPlatform())
		{
			Result->MinQualityLevelLODs.StripQualityLevelForCooking(*PlatformName);
			Result->MinQualityLevelLODs.Default = Result->MinQualityLevelLODs.GetValueForPlatform(GenerationContext.CompilationContext->Options.TargetPlatform);
			Result->MinLODs.Default = MinLODs.GetValueForPlatform(*PlatformName);
		}
		else
		{
			Result->MinQualityLevelLODs.Default = FMath::Min(Result->MinQualityLevelLODs.Default, Result->MinQualityLevelLODs.GetValueForPlatform(GenerationContext.CompilationContext->Options.TargetPlatform));
			Result->MinLODs = MinLODs;
		}
		
		uint8 FirstLODAvailable = 0;
		
		if (ensure(GenerationContext.CompilationContext) && GenerationContext.CompilationContext->Options.bIsForBaking)
		{
			// When the intention is to perform a bake generate all LODs so the resulting mesh can be then edited LOD wise as any other SKM asset
			FirstLODAvailable = 0;
		}
		else
		{
			// Find the MinLOD available for the target platform
			if (GEngine && GEngine->UseSkeletalMeshMinLODPerQualityLevels)
			{
				FirstLODAvailable = Result->MinQualityLevelLODs.Default;
			}
			else
			{
				FirstLODAvailable = Result->MinLODs.GetValueForPlatform(*PlatformName);
			}
			
			FirstLODAvailable = FMath::Clamp(FirstLODAvailable, 0, NumLODs - 1);
		}
		
		// Adjust MinQualityLevelLODs to be higher than the FirstLODAvailable;
		Result->MinQualityLevelLODs.Default = static_cast<int32>(FirstLODAvailable);
		for (TTuple<int32, int32>& Pair : Result->MinQualityLevelLODs.PerQuality)
		{
			Pair.Value = FMath::Max(Pair.Value, static_cast<int32>(FirstLODAvailable));
		}

		Result->Name = FName(Node.GetSkeletalMeshName(&GenerationContext.MacroNodesStack));
		Result->NumLODs = NumLODs;
		Result->FirstLODResident = FirstLODResident;
		Result->FirstLODAvailable = FirstLODAvailable;

		if (UEdGraphPin* ConnectedPin = FollowInputPin(*Node.SkeletalMeshPin.Get()))
		{
			FSourceSkeletalMeshOptions SkeletalMeshOptions;
			SkeletalMeshOptions.NumLODs = NumLODs;
			SkeletalMeshOptions.FirstLODAvailable = FirstLODAvailable;

			Result->SkeletalMesh = GenerateMutableSourceSkeletalMesh(ConnectedPin, GenerationContext, SkeletalMeshOptions);
		}

		if (USkeleton* Skeleton = LoadObject(Node.Skeleton))
		{
			constexpr bool bDuplicateSkeleton = false;
			Result->SkeletonId = GenerationContext.CompilationContext->PassthroughObjectFactory.Add(*Skeleton, bDuplicateSkeleton);
		}

		constexpr bool bDuplicatePhysicsAsset = false;

		if (UPhysicsAsset* PhysicsAsset = LoadObject(Node.PhysicsAsset))
		{
			Result->PhysicsAssetId = GenerationContext.CompilationContext->PassthroughObjectFactory.Add(*PhysicsAsset, bDuplicatePhysicsAsset);
		}

		if (UPhysicsAsset* ShadowPhysicsAsset = LoadObject(Node.ShadowPhysicsAsset))
		{
			Result->ShadowPhysicsAssetId = GenerationContext.CompilationContext->PassthroughObjectFactory.Add(*ShadowPhysicsAsset, bDuplicatePhysicsAsset);
		}

		Result->bEnablePerPolyCollision = Node.bEnablePerPolyCollision;

		Result->bAllowCPUAccess.SetNum(NumLODs);
		Result->bSupportUniformlyDistributedSampling.SetNum(NumLODs);

		for (uint8 LODIndex = 0; LODIndex < NumLODs; ++LODIndex)
		{
			if (Node.LODInfo.IsValidIndex(LODIndex))
			{
				Result->bAllowCPUAccess[LODIndex] = Node.LODInfo[LODIndex].bAllowCPUAccess;
				Result->bSupportUniformlyDistributedSampling[LODIndex] = Node.LODInfo[LODIndex].bSupportUniformlyDistributedSampling;
			}
		}

		return Result;
	}
	
	
	Ptr<NodeSkeletalMeshObject> GenerateMutableSourceSkeletalMeshObjectParameter(const UCustomizableObjectNodeSkeletalMeshParameter& Node, FMutableGraphGenerationContext& GenerationContext)
	{
		const FGeneratedParameterKey Key = { Node.NodeGuid, Node.GetParameterName(&GenerationContext.MacroNodesStack) };
		if (const Ptr<NodeSkeletalMeshObjectParameter>* Result = GenerationContext.GeneratedSkeletalMeshParameters.Find(Key))
		{
			return *Result;
		}
		
		Ptr<NodeSkeletalMeshObject> Result;
		
		Ptr<NodeSkeletalMeshObjectParameter> SkeletalMeshNode;
		if (const UCustomizableObjectNodeSkeletalMeshParameter* TypedNodeParam = Cast<UCustomizableObjectNodeSkeletalMeshParameter>(&Node))
		{
			SkeletalMeshNode = new NodeSkeletalMeshObjectParameter();
			SkeletalMeshNode->Name = TypedNodeParam->GetParameterName(&GenerationContext.MacroNodesStack);
			SkeletalMeshNode->UID = GenerationContext.GetNodeIdUnique(&Node).ToString();
		
			GenerationContext.SkeletalMeshParameterDefaultValues.Add(TypedNodeParam->GetParameterName(&GenerationContext.MacroNodesStack), LoadObject(TypedNodeParam->DefaultValue));

			GenerationContext.ParameterUIDataMap.Add(TypedNodeParam->GetParameterName(&GenerationContext.MacroNodesStack), FMutableParameterData(
				TypedNodeParam->ParamUIMetadata));

			Result = SkeletalMeshNode;
		}
		else
		{
			GenerationContext.Log(LOCTEXT("UnimplementedNode", "Node type not implemented yet."), &Node);
		}

		if (SkeletalMeshNode)
		{
			SkeletalMeshNode->SetMessageContext(&Node);
		}
	
		GenerationContext.GeneratedSkeletalMeshParameters.Add(Key, SkeletalMeshNode);
	
		return Result;
	}

	Ptr<NodeSkeletalMeshObject> GenerateMutableSourceSkeletalMeshObjectReference(const UCustomizableObjectNodeSkeletalMesh& Node, FMutableGraphGenerationContext& GenerationContext)
	{
	
		Ptr<NodeSkeletalMeshObjectReference> NodeObjectReference = new UE::Mutable::Private::NodeSkeletalMeshObjectReference();

		USkeletalMesh* LoadedSkeletalMesh = UE::Mutable::Private::LoadObject(Node.SkeletalMesh);

		if (LoadedSkeletalMesh)
		{
			constexpr bool bDuplicate = false;
			NodeObjectReference->ObjectId = GenerationContext.CompilationContext->PassthroughObjectFactory.Add(*LoadedSkeletalMesh, bDuplicate); 
		}

		return NodeObjectReference;
	}

	Ptr<NodeSkeletalMeshObjectSwitch> GenerateMutableSourceSkeletalMeshObjectSwitch(UCONodeSwitch& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshObjectOptions& Options)
	{
		Ptr<NodeSkeletalMeshObjectSwitch> Result = new NodeSkeletalMeshObjectSwitch();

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
					const Ptr<NodeSkeletalMeshObject> ChildNode = GenerateMutableSourceSkeletalMeshObject(ConnectedPin, GenerationContext, Options);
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

	
	Ptr<NodeSkeletalMeshObject> GenerateMutableSourceSkeletalMeshObjectConditional(const UCONodeConditional& Node, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshObjectOptions& Options)
	{
		Ptr<NodeSkeletalMeshObjectConditional> Result = new NodeSkeletalMeshObjectConditional();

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
				const FText Message = LOCTEXT("SkeletalMeshObjectConditional_MissingCondition", "Unable to generate Skeletal Mesh Object conditional node. Required Conditional connection not found.");
				GenerationContext.Log(Message, &Node, EMessageSeverity::Error);
			}
		}

		// True option
		{
			UEdGraphPin* TrueOptionPin = Node.TrueOptionPinReference.Get();
			check(TrueOptionPin);
			if (const UEdGraphPin* TruePin = FollowInputPin(*TrueOptionPin))
			{
				Result->True = GenerateMutableSourceSkeletalMeshObject(TruePin, GenerationContext, Options);
			}
		}

		// False option
		{
			UEdGraphPin* FalseOptionPin = Node.FalseOptionPinReference.Get();
			check(FalseOptionPin);
			if (const UEdGraphPin* FalsePin = FollowInputPin(*FalseOptionPin))
			{
				Result->False = GenerateMutableSourceSkeletalMeshObject(FalsePin, GenerationContext, Options);
			}
		}

		return Result;
	}


	Ptr<NodeSkeletalMeshObject> GenerateMutableSourceSkeletalMeshObject(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshObjectOptions& InOptions)
	{
		MUTABLE_CPUPROFILER_SCOPE(GenerateMutableSourceSkeletalMeshObject);

		check(Pin)
		RETURN_ON_CYCLE(*Pin, GenerationContext)

		CheckNode(*Pin, GenerationContext);

		UCustomizableObjectNode* Node = CastChecked<UCustomizableObjectNode>(Pin->GetOwningNode());
		
		FGeneratedSourceSkeletalMeshObjectKey Key;
		Key.Options = InOptions;
		Key.Pin = Pin;
		Key.MacroContext = GenerationContext.MacroNodesStack;

		bool bCacheNode = true;
		Ptr<NodeSkeletalMeshObject> Result;
		
		if (const FGeneratedSourceSkeletalMeshObjectData* Generated = GenerationContext.GeneratedSourceSkeletalMeshObject.Find(Key))
		{
			return Generated->Node;
		}

		if (UCONodeSkeletalMeshObjectMake* CONodeSkeletalMeshMake = Cast<UCONodeSkeletalMeshObjectMake>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshObjectConvert(*CONodeSkeletalMeshMake, GenerationContext);
		}
		else if (UCustomizableObjectNodeSkeletalMeshParameter* CONodeSkeletalMeshParameter = Cast<UCustomizableObjectNodeSkeletalMeshParameter>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshObjectParameter(*CONodeSkeletalMeshParameter, GenerationContext);
		}
		else if (UCustomizableObjectNodeSkeletalMesh* CustomizableObjectNodeSkeletalMesh = Cast<UCustomizableObjectNodeSkeletalMesh>(Node))
		{
			Result = GenerateMutableSourceSkeletalMeshObjectReference(*CustomizableObjectNodeSkeletalMesh, GenerationContext);
		}
		else if (UCONodeSwitch* SkeletalMeshSwitchNode = CastSwitch(Node, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh_Passthrough))
		{
			Result = GenerateMutableSourceSkeletalMeshObjectSwitch(*SkeletalMeshSwitchNode, GenerationContext, InOptions);
		}
		else if (UCONodeConditional* SkeletalMeshConditionalNode = CastConditional(Node, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh_Passthrough))
		{
			Result = GenerateMutableSourceSkeletalMeshObjectConditional(*SkeletalMeshConditionalNode, GenerationContext, InOptions);
		}
		else if (Cast<UCustomizableObjectNodeMacroInstance>(Node))
		{
			bCacheNode = false;

			Result = GenerateMutableSourceMacro<UE::Mutable::Private::NodeSkeletalMeshObject>(*Pin, GenerationContext, GenerateMutableSourceSkeletalMeshObject, AsConst(InOptions));
		}
		else if (Cast<UCustomizableObjectNodeTunnel>(Node))
		{
			bCacheNode = false;

			Result = GenerateMutableSourceMacro<UE::Mutable::Private::NodeSkeletalMeshObject>(*Pin, GenerationContext, GenerateMutableSourceSkeletalMeshObject, AsConst(InOptions));
		}
		else
		{
			GenerationContext.Log(LOCTEXT("UnimplementedNode", "Node type not implemented yet."), Node);
		}
		
		// TODO GMT Temporal hack. Once the SKM is created in Core this is no longer needed.
		if (InOptions.bNeedsCast && (Cast<UCustomizableObjectNodeSkeletalMeshParameter>(Node) || Cast<UCustomizableObjectNodeSkeletalMesh>(Node)))
		{
			Ptr<NodeSkeletalMeshObjectCast> NodeCast = new NodeSkeletalMeshObjectCast();
			NodeCast->Object = Result;

			Result = NodeCast;
		}
		
		if (Result)
		{
			Result->SetMessageContext(Node);
		}

		if (bCacheNode)
		{
			FGeneratedSourceSkeletalMeshObjectData Data;
			Data.Node = Result;
			
			GenerationContext.GeneratedSourceSkeletalMeshObject.Add(Key, Data);
			GenerationContext.GeneratedNodes.Add(Node);
		}
		
		return Result;
	}
}


#undef LOCTEXT_NAMESPACE
