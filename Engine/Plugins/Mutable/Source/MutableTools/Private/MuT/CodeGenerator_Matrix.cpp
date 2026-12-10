// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "MuT/CodeGenerator.h"

#include "MuT/ASTOpConstantMatrix.h"
#include "MuT/ASTOpConditional.h"
#include "MuT/ASTOpSwitch.h"
#include "MuT/NodeMatrixConstant.h"
#include "MuT/NodeMatrixParameter.h"
#include "MuT/NodeMatrixConditional.h"
#include "MuT/NodeMatrixSwitch.h"

namespace UE::Mutable::Private
{

	void CodeGenerator::GenerateMatrix(FMatrixGenerationResult& Result, const FGenericGenerationOptions& Options, const Ptr<const NodeMatrix>& Untyped)
	{
		if (!Untyped)
		{
			Result = FMatrixGenerationResult();
			return;
		}

		// See if it was already generated
		FGeneratedCacheKey Key;
		Key.Node = Untyped;
		Key.Options = Options;
		if (TOptional<FMatrixGenerationResult> Found = GeneratedMatrices.Find(Key))
		{
			Result = *Found;
			return;
		}

		if (Untyped->GetType() == NodeMatrixConstant::GetStaticType())
		{
			const NodeMatrixConstant* Constant = static_cast<const NodeMatrixConstant*>(Untyped.get());
			GenerateMatrix_Constant(Result, Options, Constant);
		}
		else if (Untyped->GetType() == NodeMatrixParameter::GetStaticType())
		{
			const NodeMatrixParameter* Parameter = static_cast<const NodeMatrixParameter*>(Untyped.get());
			GenerateMatrix_Parameter(Result, Options, Parameter);
		}
		else if (Untyped->GetType() == NodeMatrixConditional::GetStaticType())
		{
			const NodeMatrixConditional* Conditional = static_cast<const NodeMatrixConditional*>(Untyped.get());
			GenerateMatrix_Conditional(Result, Options, Conditional);
		}
		else if (Untyped->GetType() == NodeMatrixSwitch::GetStaticType())
		{
			const NodeMatrixSwitch* Switch = static_cast<const NodeMatrixSwitch*>(Untyped.get());
			GenerateMatrix_Switch(Result, Options, Switch);
		}

		Result = GeneratedMatrices.FindOrAdd(Key, Result);
	}

	//-------------------------------------------------------------------------------------------------
	void CodeGenerator::GenerateMatrix_Constant(FMatrixGenerationResult& result, const FGenericGenerationOptions& Options, const Ptr<const NodeMatrixConstant>& Typed)
	{
		Ptr<ASTOpConstantMatrix> op = new ASTOpConstantMatrix();
		op->value = Typed->Value;
		result.op = op;
	}

	void CodeGenerator::GenerateMatrix_Parameter(FMatrixGenerationResult& result, const FGenericGenerationOptions& Options, const Ptr<const NodeMatrixParameter>& Typed)
	{
		Ptr<ASTOpParameter> op;

		Ptr<ASTOpParameter>* Found = nullptr;
		{
			UE::TUniqueLock Lock(FirstPass.ParameterNodes.Mutex);
			Found = FirstPass.ParameterNodes.GenericParametersCache.Find(Typed.get());
			if (!Found)
			{
				FParameterDesc param;
				param.Name = Typed->Name;
				bool bParseOk = FGuid::Parse(Typed->Uid, param.UID);
				check(bParseOk);
				param.Type = EParameterType::Matrix;
				param.DefaultValue.Set<FParamMatrixType>(Typed->DefaultValue);

				op = new ASTOpParameter();
				op->Type = EOpType::MA_PARAMETER;
				op->Parameter = param;

				FirstPass.ParameterNodes.GenericParametersCache.Add(Typed.get(), op);
			}
			else
			{
				op = *Found;
			}
		}

		result.op = op;
	}

	//-------------------------------------------------------------------------------------------------
	void CodeGenerator::GenerateMatrix_Conditional(FMatrixGenerationResult& result, const FGenericGenerationOptions& Options, const Ptr<const NodeMatrixConditional>& Typed)
	{
		const NodeMatrixConditional& node = *Typed;

		Ptr<ASTOpConditional> op = new ASTOpConditional();
		op->type = EOpType::MA_CONDITIONAL;

		// Condition
		if (node.Condition)
		{
			FBoolGenerationResult ConditionResult;
			GenerateBool(ConditionResult, Options, node.Condition);
			op->condition = ConditionResult.op;
		}
		else
		{
			// This argument is required
			op->condition = GenerateMissingBoolCode(TEXT("Conditional Condition"), true, Typed->GetMessageContext());
		}

		check(op->condition);

		// Options
		if (node.True)
		{
			FMatrixGenerationResult OptionResult;
			GenerateMatrix(OptionResult, Options, node.True);
			op->yes = OptionResult.op;
		}

		if (node.False)
		{
			FMatrixGenerationResult OptionResult;
			GenerateMatrix(OptionResult, Options, node.False);
			op->no = OptionResult.op;
		}

		result.op = op;
	}

	//-------------------------------------------------------------------------------------------------
	void CodeGenerator::GenerateMatrix_Switch(FMatrixGenerationResult& result, const FGenericGenerationOptions& Options, const Ptr<const NodeMatrixSwitch>& Typed)
	{
		const NodeMatrixSwitch& node = *Typed;

		if (node.Options.IsEmpty())
		{
			result = FMatrixGenerationResult();
			return;
		}

		Ptr<ASTOpSwitch> op = new ASTOpSwitch();
		op->Type = EOpType::MA_SWITCH;

		// Variable value
		if (node.Parameter)
		{
			FScalarGenerationResult ParameterResult;
			GenerateScalar(ParameterResult, Options, node.Parameter.get());
			op->Variable = ParameterResult.op;
		}
		else
		{
			// This argument is required
			op->Variable = GenerateMissingScalarCode(TEXT("Switch variable"), 0.0f, Typed->GetMessageContext());
		}

		// Options
		op->Cases.Reserve(node.Options.Num());
		for (int32 OptionIndex = 0; OptionIndex < node.Options.Num(); ++OptionIndex)
		{
			Ptr<ASTOp> Branch = nullptr;

			if (node.Options[OptionIndex])
			{
				FMatrixGenerationResult OptionResult;
				GenerateMatrix(OptionResult, Options, node.Options[OptionIndex]);
				Branch = OptionResult.op;
			}

			// An unconnected option is kept as a null branch, so the case indices stay aligned with the
			// enum values the selector produces.
			op->Cases.Emplace(OptionIndex, op, Branch);
		}

		result.op = op;
	}

}
