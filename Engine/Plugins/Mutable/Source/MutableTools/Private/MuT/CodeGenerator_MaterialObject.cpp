// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ASTOpConditional.h"
#include "ASTOpObjectLoad.h"
#include "ASTOpParameter.h"
#include "ASTOpSoftObjectConstant.h"
#include "ASTOpSwitch.h"
#include "CodeGenerator.h"

#include "MuT/NodeMaterialObject.h"
#include "MuT/NodeMaterialObjectConditional.h"
#include "MuT/NodeMaterialObjectParameter.h"
#include "MuT/NodeMaterialObjectReference.h"
#include "MuT/NodeMaterialObjectSwitch.h"


namespace UE::Mutable::Private
{
	void CodeGenerator::GenerateMaterialObject(FMaterialObjectGenerationResult& Result, const FGenericGenerationOptions& Options, const Ptr<const NodeMaterialObject>& Node)
	{
		if (!Node)
		{
			Result = FMaterialObjectGenerationResult();
			return;
		}

		FGeneratedCacheKey Key;
		Key.Node = Node;
		Key.Options = Options;
		if (TOptional<FMaterialObjectGenerationResult> Found = GeneratedMaterialObjects.Find(Key))
		{
			Result = *Found;
			return;
		}

		switch (Node->GetType()->Type)
		{
		case Node::EType::MaterialObjectParameter:
			GenerateMaterialObject_Parameter(Result, Options, static_cast<const NodeMaterialObjectParameter*>(Node.get()));
			break;

		case Node::EType::MaterialObjectReference:
			GenerateMaterialObject_Reference(Result, Options, static_cast<const NodeMaterialObjectReference*>(Node.get()));
			break;

		case Node::EType::MaterialObjectSwitch:
			GenerateMaterialObject_Switch(Result, Options, static_cast<const NodeMaterialObjectSwitch*>(Node.get()));
			break;

		case Node::EType::MaterialObjectConditional:
			GenerateMaterialObject_Conditional(Result, Options, static_cast<const NodeMaterialObjectConditional*>(Node.get()));
			break;

		default:
			unimplemented();
		}

		Result = GeneratedMaterialObjects.FindOrAdd(Key, Result);
	}


	void CodeGenerator::GenerateMaterialObject_Parameter(FMaterialObjectGenerationResult& Result, const FGenericGenerationOptions& Options, const NodeMaterialObjectParameter* Node)
	{
		Ptr<ASTOpParameter> ParameterOp;

		Ptr<ASTOpParameter>* Found = nullptr;
		{
			UE::TUniqueLock Lock(FirstPass.ParameterNodes.Mutex);
			Found = FirstPass.ParameterNodes.GenericParametersCache.Find(Node);
			if (!Found)
			{
				ParameterOp = new ASTOpParameter();
				ParameterOp->Type = EOpType::SO_PARAMETER;

				ParameterOp->Parameter.Name = Node->Name;
				bool bParseOk = FGuid::Parse(Node->UID, ParameterOp->Parameter.UID);
				check(bParseOk);
				ParameterOp->Parameter.Type = EParameterType::Material;
				ParameterOp->Parameter.DefaultValue.Set<FParamSoftObjectType>(FParamSoftObjectType());

				FirstPass.ParameterNodes.GenericParametersCache.Add(Node, ParameterOp);
			}
			else
			{
				ParameterOp = *Found;
			}
		}

		Ptr<ASTOpObjectLoad> LoadOp = new ASTOpObjectLoad();
		LoadOp->SoftObject = ParameterOp;

		Result.MaterialObjectOp = LoadOp;
	}


	void CodeGenerator::GenerateMaterialObject_Reference(FMaterialObjectGenerationResult& Result, const FGenericGenerationOptions& Options, const NodeMaterialObjectReference* Node)
	{
		Ptr<ASTOpSoftObjectConstant> SoftObjectOp = new ASTOpSoftObjectConstant();
		SoftObjectOp->ObjectId = Node->ObjectId;

		Ptr<ASTOpObjectLoad> LoadOp = new ASTOpObjectLoad();
		LoadOp->SoftObject = SoftObjectOp;

		Result.MaterialObjectOp = LoadOp;
	}


	void CodeGenerator::GenerateMaterialObject_Switch(FMaterialObjectGenerationResult& Result, const FGenericGenerationOptions& Options, const NodeMaterialObjectSwitch* Node)
	{
		// Also without options: a switch selecting nothing is a null material
		Ptr<ASTOpSwitch> SwitchOp = new ASTOpSwitch();
		SwitchOp->Type = EOpType::HO_SWITCH;

		if (Node->Parameter)
		{
			FScalarGenerationResult ParameterResult;
			GenerateScalar(ParameterResult, Options, Node->Parameter.get());
			SwitchOp->Variable = ParameterResult.op;
		}
		else
		{
			SwitchOp->Variable = GenerateMissingScalarCode(TEXT("Switch variable"), 0.0f, Node->GetMessageContext());
		}

		for (int32 OptionIndex = 0; OptionIndex < Node->Options.Num(); ++OptionIndex)
		{
			FMaterialObjectGenerationResult OptionResult;
			GenerateMaterialObject(OptionResult, Options, Node->Options[OptionIndex]);
			SwitchOp->Cases.Emplace(OptionIndex, SwitchOp, OptionResult.MaterialObjectOp);
		}

		Result.MaterialObjectOp = SwitchOp;
	}


	void CodeGenerator::GenerateMaterialObject_Conditional(FMaterialObjectGenerationResult& Result, const FGenericGenerationOptions& Options, const NodeMaterialObjectConditional* Node)
	{
		Ptr<ASTOpConditional> ConditionalOp = new ASTOpConditional();
		ConditionalOp->type = EOpType::HO_CONDITIONAL;

		if (Node->Condition)
		{
			FBoolGenerationResult ConditionResult;
			GenerateBool(ConditionResult, Options, Node->Condition);
			ConditionalOp->condition = ConditionResult.op;
		}
		else
		{
			ConditionalOp->condition = GenerateMissingBoolCode(TEXT("Conditional condition"), true, Node->GetMessageContext());
		}

		FMaterialObjectGenerationResult TrueResult;
		GenerateMaterialObject(TrueResult, Options, Node->True);
		ConditionalOp->yes = TrueResult.MaterialObjectOp;

		FMaterialObjectGenerationResult FalseResult;
		GenerateMaterialObject(FalseResult, Options, Node->False);
		ConditionalOp->no = FalseResult.MaterialObjectOp;

		Result.MaterialObjectOp = ConditionalOp;
	}
}
