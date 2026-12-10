// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAL/PlatformCrt.h"
#include "Misc/AssertionMacros.h"
#include "MuR/Operations.h"
#include "MuR/Parameters.h"
#include "MuR/Ptr.h"
#include "MuT/AST.h"
#include "MuT/ASTOpConstantProjector.h"
#include "MuT/ASTOpConditional.h"
#include "MuT/ASTOpParameter.h"
#include "MuT/ASTOpSwitch.h"
#include "MuT/CodeGenerator.h"
#include "MuT/ErrorLog.h"
#include "MuT/NodeProjector.h"
#include "MuT/NodeProjectorConditional.h"
#include "MuT/NodeProjectorSwitch.h"


namespace UE::Mutable::Private
{


	void CodeGenerator::GenerateProjector(FProjectorGenerationResult& OutResult, const FGenericGenerationOptions& Options, const Ptr<const NodeProjector>& Untyped)
	{
		if (!Untyped)
		{
			OutResult = FProjectorGenerationResult();
			return;
		}

		// See if it was already generated
		FGeneratedCacheKey Key;
		Key.Node = Untyped;
		Key.Options = Options;
		if (TOptional<FProjectorGenerationResult> Found = GeneratedProjectors.Find(Key))
		{
			OutResult = *Found;
			return;
		}

		// Generate for each different type of node
		if ( Untyped->GetType()== NodeProjectorConstant::GetStaticType() )
		{
			GenerateProjector_Constant(OutResult, Options, static_cast<const NodeProjectorConstant*>(Untyped.get()));
		}
		else if (Untyped->GetType() == NodeProjectorParameter::GetStaticType() )
		{
			GenerateProjector_Parameter(OutResult, Options, static_cast<const NodeProjectorParameter*>(Untyped.get()));
		}
		else if (Untyped->GetType() == NodeProjectorConditional::GetStaticType() )
		{
			GenerateProjector_Conditional(OutResult, Options, static_cast<const NodeProjectorConditional*>(Untyped.get()));
		}
		else if (Untyped->GetType() == NodeProjectorSwitch::GetStaticType() )
		{
			GenerateProjector_Switch(OutResult, Options, static_cast<const NodeProjectorSwitch*>(Untyped.get()));
		}
		else
		{
			check(false);
		}


		// Cache the result
		OutResult = GeneratedProjectors.FindOrAdd(Key, OutResult);
	}


	//-------------------------------------------------------------------------------------------------
	void CodeGenerator::GenerateProjector_Constant(FProjectorGenerationResult& result, const FGenericGenerationOptions& Options,
		const Ptr<const NodeProjectorConstant>& Node)
	{
		Ptr<ASTOpConstantProjector> op = new ASTOpConstantProjector();
		FProjector p;
		p.type = Node->Type;
		p.position = Node->Position;
		p.direction = Node->Direction;
		p.up = Node->Up;
		p.scale = Node->Scale;
		p.projectionAngle = Node->ProjectionAngle;
		op->value = p;

		result.op = op;
		result.type = op->value.type;
	}


	void CodeGenerator::GenerateProjector_Parameter(FProjectorGenerationResult& OutResult, const FGenericGenerationOptions& Options,
		const Ptr<const NodeProjectorParameter>& Node)
	{
		Ptr<ASTOpParameter> op;

		Ptr<ASTOpParameter>* Found = nullptr;
		{
			UE::TUniqueLock Lock(FirstPass.ParameterNodes.Mutex);
			Found = FirstPass.ParameterNodes.GenericParametersCache.Find(Node);
			if (!Found)
			{
				FParameterDesc param;
				param.Name = Node->Name;
				bool bParseOk = FGuid::Parse(Node->UID, param.UID);
				check(bParseOk);
				param.Type = EParameterType::Projector;

				FProjector p;
				p.type = Node->Type;
				p.position = Node->Position;
				p.direction = Node->Direction;
				p.up = Node->Up;
				p.scale = Node->Scale;
				p.projectionAngle = Node->ProjectionAngle;

				param.DefaultValue.Set<FParamProjectorType>(p);

				op = new ASTOpParameter();
				op->Type = EOpType::PR_PARAMETER;
				op->Parameter = param;

				FirstPass.ParameterNodes.GenericParametersCache.Add(Node, op);
			}
			else
			{
				op = *Found;
			}
		}

		const FProjector& Projector = op->Parameter.DefaultValue.Get<FParamProjectorType>();
		OutResult.type = Projector.type;
		OutResult.op = op;
	}


	//-------------------------------------------------------------------------------------------------
	void CodeGenerator::GenerateProjector_Conditional(FProjectorGenerationResult& OutResult, const FGenericGenerationOptions& Options,
		const Ptr<const NodeProjectorConditional>& Node)
	{
		Ptr<ASTOpConditional> op = new ASTOpConditional();
		op->type = EOpType::PR_CONDITIONAL;

		// Condition
		if (Node->Condition)
		{
			FBoolGenerationResult ConditionResult;
			GenerateBool(ConditionResult, Options, Node->Condition);
			op->condition = ConditionResult.op;
		}
		else
		{
			// This argument is required
			op->condition = GenerateMissingBoolCode(TEXT("Conditional Condition"), true, Node->GetMessageContext());
		}

		check(op->condition);

		// This type will be computed using the TRUE and FALSE branches using for it the less restrictive (the one that requires the most geometry to exist)
		OutResult.type = EProjectorType::Planar;

		// Options
		if (Node->True)
		{
			FProjectorGenerationResult OptionResult;
			GenerateProjector(OptionResult, Options, Node->True);
			op->yes = OptionResult.op;
			OutResult.type = OptionResult.type;
		}

		if (Node->False)
		{
			FProjectorGenerationResult OptionResult;
			GenerateProjector(OptionResult, Options, Node->False);
			op->no = OptionResult.op;

			// Wrapping type is the less restrictive type of projector. We can only update the outType to be less restrictive, and not the other way around.
			if (OutResult.type != EProjectorType::Wrapping)
			{
				OutResult.type = OptionResult.type;
			}
		}

		OutResult.op = op;
	}


	//-------------------------------------------------------------------------------------------------
	void CodeGenerator::GenerateProjector_Switch(FProjectorGenerationResult& OutResult, const FGenericGenerationOptions& Options,
		const Ptr<const NodeProjectorSwitch>& Node)
	{
		if (Node->Options.IsEmpty())
		{
			OutResult = FProjectorGenerationResult();
			return;
		}

		Ptr<ASTOpSwitch> op = new ASTOpSwitch();
		op->Type = EOpType::PR_SWITCH;

		// Variable value
		if (Node->Parameter)
		{
			FScalarGenerationResult ParameterResult;
			GenerateScalar(ParameterResult, Options, Node->Parameter.get());
			op->Variable = ParameterResult.op;
		}
		else
		{
			// This argument is required
			op->Variable = GenerateMissingScalarCode(TEXT("Switch variable"), 0.0f, Node->GetMessageContext());
		}

		// This type will be computed using the options, using for it the less restrictive (the one that requires the most geometry to exist)
		OutResult.type = EProjectorType::Planar;

		// Options
		op->Cases.Reserve(Node->Options.Num());
		for (int32 OptionIndex = 0; OptionIndex < Node->Options.Num(); ++OptionIndex)
		{
			Ptr<ASTOp> Branch = nullptr;

			if (Node->Options[OptionIndex])
			{
				FProjectorGenerationResult OptionResult;
				GenerateProjector(OptionResult, Options, Node->Options[OptionIndex]);
				Branch = OptionResult.op;

				// Wrapping type is the less restrictive type of projector. We can only update the outType to be less restrictive, and not the other way around.
				if (OutResult.type != EProjectorType::Wrapping)
				{
					OutResult.type = OptionResult.type;
				}
			}

			// The source graph is expected to provide every option, but a null one is still emitted as a null
			// branch rather than skipped, so the case indices stay aligned with the values the selector produces.
			op->Cases.Emplace(OptionIndex, op, Branch);
		}

		OutResult.op = op;
	}


	//-------------------------------------------------------------------------------------------------
	void CodeGenerator::GenerateMissingProjectorCode(FProjectorGenerationResult& result,
		const void* errorContext)
	{
		// Log an error message
		ErrorLog->Add("Required projector connection not found.", ELMT_ERROR, errorContext);

		FProjector p;
		p.type = EProjectorType::Planar;

		p.direction = { 1, 0 ,0 };
		p.up = { 0, 0, 1 };
		p.position = { 0.0f, 0.0f, 0.0f };
		p.scale = { 1.0f, 1.0f, 1.0f };

		Ptr<ASTOpConstantProjector> op = new ASTOpConstantProjector();
		op->value = p;

		result.op = op;
		result.type = p.type;
	}

}
