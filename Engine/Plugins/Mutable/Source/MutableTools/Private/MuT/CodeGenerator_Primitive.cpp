// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/CodeGenerator.h"

#include "MuT/ASTOpConditional.h"
#include "MuT/ASTOpConstantPrimitive.h"
#include "MuT/ASTOpPrimitiveBuildExpr.h"
#include "MuT/ASTOpPrimitiveTransform.h"
#include "MuT/ASTOpParameter.h"
#include "MuT/ASTOpSwitch.h"
#include "MuT/NodePrimitiveBuildExpr.h"
#include "MuT/NodePrimitiveConditional.h"
#include "MuT/NodePrimitiveConstant.h"
#include "MuT/NodePrimitiveParameter.h"
#include "MuT/NodePrimitiveSwitch.h"
#include "MuT/NodePrimitiveTransform.h"

namespace UE::Mutable::Private
{

	void CodeGenerator::GeneratePrimitive(FPrimitiveGenerationResult& Result, const FGenericGenerationOptions& Options, const Ptr<const NodePrimitive>& Untyped)
	{
		if (!Untyped)
		{
			Result = FPrimitiveGenerationResult();
			return;
		}

		// See if it was already generated
		FGeneratedCacheKey Key;
		Key.Node = Untyped;
		Key.Options = Options;
		if (TOptional<FPrimitiveGenerationResult> Found = GeneratedPrimitives.Find(Key))
		{
			Result = *Found;
			return;
		}

		if (Untyped->GetType() == NodePrimitiveConstant::GetStaticType())
		{
			const NodePrimitiveConstant* Constant = static_cast<const NodePrimitiveConstant*>(Untyped.get());
			GeneratePrimitive_Constant(Result, Options, Constant);
		}
		else if (Untyped->GetType() == NodePrimitiveParameter::GetStaticType())
		{
			const NodePrimitiveParameter* Parameter = static_cast<const NodePrimitiveParameter*>(Untyped.get());
			GeneratePrimitive_Parameter(Result, Options, Parameter);
		}
		else if (Untyped->GetType() == NodePrimitiveSwitch::GetStaticType())
		{
			const NodePrimitiveSwitch* Switch = static_cast<const NodePrimitiveSwitch*>(Untyped.get());
			GeneratePrimitive_Switch(Result, Options, Switch);
		}
		else if (Untyped->GetType() == NodePrimitiveConditional::GetStaticType())
		{
			const NodePrimitiveConditional* Conditional = static_cast<const NodePrimitiveConditional*>(Untyped.get());
			GeneratePrimitive_Conditional(Result, Options, Conditional);
		}
		else if (Untyped->GetType() == NodePrimitiveBuildExpr::GetStaticType())
		{
			const NodePrimitiveBuildExpr* BuildExpr = static_cast<const NodePrimitiveBuildExpr*>(Untyped.get());
			GeneratePrimitive_BuildExpr(Result, Options, BuildExpr);
		}

		else if (Untyped->GetType() == NodePrimitiveTransform::GetStaticType())
		{
			const NodePrimitiveTransform* Transform = static_cast<const NodePrimitiveTransform*>(Untyped.get());
			GeneratePrimitive_Transform(Result, Options, Transform);
		}

		Result = GeneratedPrimitives.FindOrAdd(Key, Result);
	}


	//-------------------------------------------------------------------------------------------------
	void CodeGenerator::GeneratePrimitive_Constant(FPrimitiveGenerationResult& Result, const FGenericGenerationOptions& Options, const Ptr<const NodePrimitiveConstant>& Typed)
	{
		Ptr<ASTOpConstantPrimitive> Op = new ASTOpConstantPrimitive();
		Op->Value = Typed->Value;
		Result.op = Op;
	}

	Ptr<ASTOp> GenerateEmptyPrimitive()
	{
		Ptr<ASTOpConstantPrimitive> Op = new ASTOpConstantPrimitive();
		Op->Value = MakeEmpty();

		return Op;
	}

	void CodeGenerator::GeneratePrimitive_BuildExpr(FPrimitiveGenerationResult& Result, const FGenericGenerationOptions& Options, const Ptr<const NodePrimitiveBuildExpr>& Typed)
	{
		Ptr<ASTOpPrimitiveBuildExpr> Op = new ASTOpPrimitiveBuildExpr();
		Op->OperationType = Typed->Operation;

		for (const Ptr<NodePrimitive>& Operant : Typed->Operants)
		{
			FPrimitiveGenerationResult OperantResult;
			GeneratePrimitive(OperantResult, Options, Operant);

			if (OperantResult.op)
			{
				Op->Operants.Emplace(Op, OperantResult.op);
			}
			else
			{
				Op->Operants.Emplace(Op, GenerateEmptyPrimitive());
			}
		}

		Result.op = Op;
	}


	void CodeGenerator::GeneratePrimitive_Transform(FPrimitiveGenerationResult& Result, const FGenericGenerationOptions& Options, const Ptr<const NodePrimitiveTransform>& Typed)
	{
		FPrimitiveGenerationResult SourceResult;
		GeneratePrimitive(SourceResult, Options, Typed->Source);

		if (!SourceResult.op)
		{
			SourceResult.op = GenerateEmptyPrimitive();
		}

		if (!Typed->Matrix)
		{
			ErrorLog->Add("Primitive Transform transform matrix node is not set.", ELMT_ERROR, Typed->GetMessageContext());
			Result.op = SourceResult.op;

			return;
		}

		FMatrixGenerationResult MatrixResult;
		GenerateMatrix(MatrixResult, Options, Typed->Matrix);
	
		Ptr<ASTOpPrimitiveTransform> Op = new ASTOpPrimitiveTransform();

		Op->Matrix = MatrixResult.op;
		Op->Source = SourceResult.op;

		Result.op = Op;
	}


	void CodeGenerator::GeneratePrimitive_Parameter(FPrimitiveGenerationResult& Result, const FGenericGenerationOptions& Options, const Ptr<const NodePrimitiveParameter>& Typed)
	{
		Ptr<ASTOpParameter> Op;

		Ptr<ASTOpParameter>* Found = nullptr;
		{
			UE::TUniqueLock Lock(FirstPass.ParameterNodes.Mutex);
			Found = FirstPass.ParameterNodes.GenericParametersCache.Find(Typed.get());
			if (!Found)
			{
				FParameterDesc Param;
				Param.Name = Typed->Name;
				bool bParseOk = FGuid::Parse(Typed->Uid, Param.UID);
				check(bParseOk);
				Param.Type = EParameterType::Primitive;
				Param.DefaultValue.Set<FParamPrimitiveType>(Typed->DefaultValue);

				Op = new ASTOpParameter();
				Op->Type = EOpType::PE_PARAMETER;
				Op->Parameter = Param;

				FirstPass.ParameterNodes.GenericParametersCache.Add(Typed.get(), Op);
			}
			else
			{
				Op = *Found;
			}
		}

		Result.op = Op;
	}


	void CodeGenerator::GeneratePrimitive_Switch(FPrimitiveGenerationResult& Result, const FGenericGenerationOptions& Options, const Ptr<const NodePrimitiveSwitch>& Typed)
	{
		if (Typed->Options.IsEmpty())
		{
			Result = FPrimitiveGenerationResult();
			return;
		}

		Ptr<ASTOpSwitch> Op = new ASTOpSwitch();
		Op->Type = EOpType::PE_SWITCH;

		if (Typed->Parameter)
		{
			FScalarGenerationResult ParameterResult;
			GenerateScalar(ParameterResult, Options, Typed->Parameter.get());
			Op->Variable = ParameterResult.op;
		}
		else
		{
			Op->Variable = GenerateMissingScalarCode(TEXT("Switch variable"), 0.0f, Typed->GetMessageContext());
		}

		Op->Cases.Reserve(Typed->Options.Num());
		for (int32 OptionIndex = 0; OptionIndex < Typed->Options.Num(); ++OptionIndex)
		{
			FPrimitiveGenerationResult OptionResult;
			GeneratePrimitive(OptionResult, Options, Typed->Options[OptionIndex]);

			// An unconnected option is kept as a null branch, so the case indices stay aligned with the
			// enum values the selector produces.
			Op->Cases.Emplace(static_cast<int16>(OptionIndex), Op, OptionResult.op);
		}

		Result.op = Op;
	}


	void CodeGenerator::GeneratePrimitive_Conditional(FPrimitiveGenerationResult& Result, const FGenericGenerationOptions& Options, const Ptr<const NodePrimitiveConditional>& Typed)
	{
		Ptr<ASTOpConditional> Op = new ASTOpConditional();
		Op->type = EOpType::PE_CONDITIONAL;

		if (Typed->Condition)
		{
			FBoolGenerationResult ConditionResult;
			GenerateBool(ConditionResult, Options, Typed->Condition);
			Op->condition = ConditionResult.op;
		}
		else
		{
			// This argument is required
			Op->condition = GenerateMissingBoolCode(TEXT("Conditional Condition"), true, Typed->GetMessageContext());
		}

		check(Op->condition);

		// An unconnected branch is kept as a null branch, which means no primitive for that outcome.
		if (Typed->True)
		{
			FPrimitiveGenerationResult TrueResult;
			GeneratePrimitive(TrueResult, Options, Typed->True);
			Op->yes = TrueResult.op;
		}

		if (Typed->False)
		{
			FPrimitiveGenerationResult FalseResult;
			GeneratePrimitive(FalseResult, Options, Typed->False);
			Op->no = FalseResult.op;
		}

		Result.op = Op;
	}

}
