// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ASTOpConditional.h"
#include "ASTOpSkeletalMeshMerge.h"
#include "ASTOpSkeletalMeshObjectConvert.h"
#include "ASTOpSkeletalMeshToMutable.h"
#include "ASTOpObjectLoad.h"
#include "ASTOpSoftObjectConstant.h"
#include "CodeGenerator.h"

#include "ASTOpSkeletalMeshNew.h"
#include "MuT/NodeSkeletalMeshConvert.h"
#include "MuT/NodeSkeletalMeshObjectConvert.h"
#include "MuT/NodeSkeletalMeshObjectCast.h"
#include "MuT/NodeSkeletalMeshObjectParameter.h"
#include "MuT/NodeSkeletalMeshObjectReference.h"
#include "MuT/NodeSkeletalMeshObjectSwitch.h"
#include "MuT/NodeSkeletalMeshObjectConditional.h"


namespace UE::Mutable::Private
{
    void CodeGenerator::GenerateSkeletalMeshObject(FSkeletalMeshObjectGenerationResult& Result, const FSkeletalMeshGenerationOptions& Options, const Ptr<const NodeSkeletalMeshObject>& Node)
    {
    	if (!Node)
    	{
    		Result = FSkeletalMeshObjectGenerationResult();
    		return;
    	}

    	// See if it was already generated
    	FGeneratedCacheKey Key;
    	Key.Node = Node;
    	Key.Options = Options.GenericOptions;
	    if (TOptional<FSkeletalMeshObjectGenerationResult> Found = GeneratedSkeletalMeshObjects.Find(Key))
	    {
	    	Result = *Found;
	    	return;
	    }

    	// Generate for each different type of node
    	switch (Node->GetType()->Type)
    	{
	    case Node::EType::SkeletalMeshObjectConvert:
    		GenerateSkeletalMeshObject_Convert(Result, Options, static_cast<const NodeSkeletalMeshObjectConvert*>(Node.get()));
    		break;

	    case Node::EType::SkeletalMeshObjectCast:
    		GenerateSkeletalMeshObject_Cast(Result, Options, static_cast<const NodeSkeletalMeshObjectCast*>(Node.get()));
    		break;

	    case Node::EType::SkeletalMeshObjectParameter:
    		GenerateSkeletalMeshObject_Parameter(Result, Options, static_cast<const NodeSkeletalMeshObjectParameter*>(Node.get()));
    		break;

	    case Node::EType::SkeletalMeshObjectReference:
    		GenerateSkeletalMeshObject_Reference(Result, Options, static_cast<const NodeSkeletalMeshObjectReference*>(Node.get()));
    		break;

		case Node::EType::SkeletalMeshObjectSwitch:
			GenerateSkeletalMeshObject_Switch(Result, Options, static_cast<const NodeSkeletalMeshObjectSwitch*>(Node.get()));
			break;
			
		case Node::EType::SkeletalMeshObjectConditional:
			GenerateSkeletalMeshObject_Conditional(Result, Options, static_cast<const NodeSkeletalMeshObjectConditional*>(Node.get()));
			break;

	    default:
    		unimplemented();
    	}
    	
    	// Cache the result
	    Result = GeneratedSkeletalMeshObjects.FindOrAdd(Key, Result);
    }


    void CodeGenerator::GenerateSkeletalMeshObject_Convert(FSkeletalMeshObjectGenerationResult& Result, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshObjectConvert* Node)
    {
    	Ptr<ASTOpSkeletalMeshObjectConvert> Op = new ASTOpSkeletalMeshObjectConvert();
    	
    	FSkeletalMeshGenerationOptions SkeletalMeshOptions(Options);
    	SkeletalMeshOptions.FirstLODAvailable = Node->FirstLODAvailable;
    	SkeletalMeshOptions.NumLODs = Node->NumLODs;

    	Ptr<ASTOp> LastSkeletalMeshOp;

    	{
    		FSkeletalMeshGenerationResult SkeletalMeshResult;
    		GenerateSkeletalMesh(SkeletalMeshResult, SkeletalMeshOptions, Node->SkeletalMesh);
    		
    		LastSkeletalMeshOp = SkeletalMeshResult.SkeletalMeshOp;
    	}
    	
    	for (const FirstPassGenerator::FSkeletalMeshData& SkeletalMesh : FirstPass.SkeletalMeshes)
    	{
    		if (SkeletalMesh.SkeletalMeshNode == Node->SkeletalMesh.get())
    		{
    			continue;
    		}
    		
    		if (SkeletalMesh.ParentSkeletalMeshName == Node->Name && SkeletalMesh.bIsEntryPoint)
    		{
    			const Ptr<ASTOp> BaseSkeletalMesh = LastSkeletalMeshOp;

    			FSkeletalMeshGenerationResult SkeletalMeshResult;
    			GenerateSkeletalMesh(SkeletalMeshResult, SkeletalMeshOptions, SkeletalMesh.SkeletalMeshNode);
    			
    			if (SkeletalMeshResult.SkeletalMeshOp)
    			{
    				Ptr<ASTOpSkeletalMeshMerge> MergeOp = new ASTOpSkeletalMeshMerge();
    				MergeOp->BaseMesh = BaseSkeletalMesh;
    				MergeOp->AddedMesh = SkeletalMeshResult.SkeletalMeshOp;
    				
    				if (SkeletalMesh.ObjectCondition)
    				{
    					Ptr<ASTOpConditional> Conditional = new ASTOpConditional();
    					Conditional->type = EOpType::SK_CONDITIONAL;
    					Conditional->condition = SkeletalMesh.ObjectCondition;
    					Conditional->no = BaseSkeletalMesh;
    					Conditional->yes = MergeOp;
    					
    					LastSkeletalMeshOp = Conditional;
    				}
    				else
    				{
    					LastSkeletalMeshOp = MergeOp;
    				}
    			}
    		}
    	}
    	
    	Op->SkeletalMesh = LastSkeletalMeshOp;

    	Op->PhysicsAssetId = Node->PhysicsAssetId;
    	Op->ShadowPhysicsAssetId = Node->ShadowPhysicsAssetId;
    	Op->bEnablePerPolyCollision = Node->bEnablePerPolyCollision;
    	Op->bSupportUniformlyDistributedSampling = Node->bSupportUniformlyDistributedSampling;
    	Op->bAllowCPUAccess = Node->bAllowCPUAccess;

    	Op->Name = Node->Name;
    	Op->NumLODs = Node->NumLODs;
    	Op->FirstLODAvailable = Node->FirstLODAvailable;
    	Op->FirstLODResident = Node->FirstLODResident;
    	
    	Op->MinLODs = Node->MinLODs;
    	Op->MinQualityLevelLODs = Node->MinQualityLevelLODs;

    	Op->LODSettingsId = Node->LODSettingsId;
    	Op->SkeletonId = Node->SkeletonId;

    	Result.SkeletalMeshOp = Op;
    }


	void CodeGenerator::GenerateSkeletalMeshObject_Cast(FSkeletalMeshObjectGenerationResult& Result, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshObjectCast* Node)
	{
		// TODO: Remove, hack. NodeSkeletalMeshObjectCast is only a shim to generate a conversion form Object to 
		// Typed PassthroughObject (e.g. FSkeletalMesh with a passthrough Object). This should be removed in favour
		// of using references or objects types. 

		Ptr<ASTOpSkeletalMeshToMutable> ToMutableOp = new ASTOpSkeletalMeshToMutable();
		ToMutableOp->bAsPassthrough = true;

		FSkeletalMeshObjectGenerationResult ObjectResult;
		
		FSkeletalMeshGenerationOptions SkeletalMeshOptions(Options);
		GenerateSkeletalMeshObject(ObjectResult, SkeletalMeshOptions, Node->Object);

		ToMutableOp->SkeletalMeshObject = ObjectResult.SkeletalMeshOp; 

		Result.SkeletalMeshOp = ToMutableOp;
	}

    void CodeGenerator::GenerateSkeletalMeshObject_Parameter(FSkeletalMeshObjectGenerationResult& Result, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshObjectParameter* Node)
	{
		Ptr<ASTOpParameter> op;

		Ptr<ASTOpParameter>* Found = nullptr;
		{
			UE::TUniqueLock Lock(FirstPass.ParameterNodes.Mutex);
			Found = FirstPass.ParameterNodes.GenericParametersCache.Find(Node);
			if (!Found)
			{
				op = new ASTOpParameter();
				op->Type = EOpType::SO_PARAMETER;

				op->Parameter.Name = Node->Name;
				bool bParseOk = FGuid::Parse(Node->UID, op->Parameter.UID);
				check(bParseOk);
				op->Parameter.Type = EParameterType::SkeletalMesh;
				op->Parameter.DefaultValue.Set<FParamSoftObjectType>(FParamSoftObjectType());

				FirstPass.ParameterNodes.GenericParametersCache.Add(Node, op);
			}
			else
			{
				op = *Found;
			}
		}

		Ptr<ASTOpObjectLoad> LoadOp = new ASTOpObjectLoad();
		LoadOp->SoftObject = op;

		Result.SkeletalMeshOp = LoadOp;
	}

    void CodeGenerator::GenerateSkeletalMeshObject_Reference(FSkeletalMeshObjectGenerationResult& Result, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshObjectReference* Node)
	{
		Ptr<ASTOpSoftObjectConstant> SoftObjectOp = new ASTOpSoftObjectConstant();
		SoftObjectOp->ObjectId = Node->ObjectId;

		Ptr<ASTOpObjectLoad> LoadOp = new ASTOpObjectLoad();
		LoadOp->SoftObject = SoftObjectOp;

		Result.SkeletalMeshOp = LoadOp;
	}

	void CodeGenerator::GenerateSkeletalMeshObject_Switch(FSkeletalMeshObjectGenerationResult& Result, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshObjectSwitch* Node)
	{
		MUTABLE_CPUPROFILER_SCOPE(NodeSkeletalmeshSwitch);

		if (Node->Options.Num() == 0)
		{
			Result.SkeletalMeshOp = nullptr;
			return;
		}

		Ptr<ASTOpSwitch> SwitchOp = new ASTOpSwitch();

		// TODO GMT Temporal hack. Once the SKM is created in Core this should be converted to HO_SWITCH
		// TODO PERE Temporal hack. Once the SKM is created in Core this should be converted to HO_SWITCH
		SwitchOp->Type = EOpType::SK_SWITCH;

		// Variable value
		if (Node->Parameter)
		{
			FScalarGenerationResult ParamResult;
			GenerateScalar(ParamResult, Options.GenericOptions, Node->Parameter.get());
			SwitchOp->Variable = ParamResult.op;
		}
		else
		{
			// This argument is required
			SwitchOp->Variable = GenerateMissingScalarCode(TEXT("Switch variable"), 0.0f, Node->GetMessageContext());
		}

		// Options
		for (int32 OptionIndex = 0; OptionIndex < Node->Options.Num(); ++OptionIndex)
		{
			Ptr<ASTOp> Branch = nullptr;

			if (Node->Options[OptionIndex])
			{
				FSkeletalMeshObjectGenerationResult BaseResult;
				GenerateSkeletalMeshObject(BaseResult, Options, Node->Options[OptionIndex]);
				Branch = BaseResult.SkeletalMeshOp;
			}

			SwitchOp->Cases.Emplace(OptionIndex, SwitchOp, Branch);
		}

		Result.SkeletalMeshOp = SwitchOp;
	}


	void CodeGenerator::GenerateSkeletalMeshObject_Conditional(FSkeletalMeshObjectGenerationResult& Result, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshObjectConditional* Node)
	{
		Ptr<ASTOpConditional> ConditionalOp = new ASTOpConditional();

		// TODO GMT Temporal hack. Once the SKM is created in Core this should be converted to HO_CONDITIONAL
		// TODO PERE Temporal hack. Once the SKM is created in Core this should be converted to HO_CONDITIONAL
		ConditionalOp->type = EOpType::SK_CONDITIONAL;

		// Condition
		if (Node->Condition)
		{
			FBoolGenerationResult ConditionResult;
			GenerateBool(ConditionResult, Options.GenericOptions, Node->Condition);
			ConditionalOp->condition = ConditionResult.op;
		}
		else
		{
			// This argument is required
			ConditionalOp->condition = GenerateMissingBoolCode(TEXT("Conditional Condition"), true, Node->GetMessageContext());
		}

		check(ConditionalOp->condition);

		// Options
		if (Node->True)
		{
			FSkeletalMeshObjectGenerationResult OptionResult;
			GenerateSkeletalMeshObject(OptionResult, Options, Node->True);
			ConditionalOp->yes = OptionResult.SkeletalMeshOp;
		}

		if (Node->False)
		{
			FSkeletalMeshObjectGenerationResult OptionResult;
			GenerateSkeletalMeshObject(OptionResult, Options, Node->False);
			ConditionalOp->no = OptionResult.SkeletalMeshOp;
		}

		Result.SkeletalMeshOp = ConditionalOp;
	}
}
