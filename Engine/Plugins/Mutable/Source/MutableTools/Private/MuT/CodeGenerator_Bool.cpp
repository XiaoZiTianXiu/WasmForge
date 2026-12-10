// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAL/PlatformCrt.h"
#include "HAL/PlatformCrt.h"
#include "Misc/AssertionMacros.h"
#include "MuR/Operations.h"
#include "MuR/Parameters.h"
#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuR/Types.h"
#include "MuT/AST.h"
#include "MuT/ASTOpConstantBool.h"
#include "MuT/ASTOpParameter.h"
#include "MuT/ASTOpBoolAnd.h"
#include "MuT/ASTOpBoolOr.h"
#include "MuT/ASTOpBoolNot.h"
#include "MuT/ASTOpBoolIsStrongObjectNull.h"
#include "MuT/CodeGenerator.h"
#include "MuT/NodeBool.h"


namespace UE::Mutable::Private
{

	void CodeGenerator::GenerateBool(FBoolGenerationResult& Result, const FGenericGenerationOptions& Options, const Ptr<const NodeBool>& Untyped)
	{
		if (!Untyped)
		{
			Result = FBoolGenerationResult();
			return;
		}

		// See if it was already generated
		FGeneratedCacheKey Key;
		Key.Node = Untyped;
		Key.Options = Options;
		if (TOptional<FBoolGenerationResult> Found = GeneratedBools.Find(Key))
		{
			Result = *Found;
			return;
		}

		// Generate for each different type of node
		if (Untyped->GetType()==NodeBoolConstant::GetStaticType())
		{
			const NodeBoolConstant* Constant = static_cast<const NodeBoolConstant*>(Untyped.get());
			GenerateBool_Constant(Result, Options, Constant);
		}
		else if (Untyped->GetType() == NodeBoolParameter::GetStaticType())
		{
			const NodeBoolParameter* Param = static_cast<const NodeBoolParameter*>(Untyped.get());
			GenerateBool_Parameter(Result, Options, Param);
		}
		else if (Untyped->GetType() == NodeBoolNot::GetStaticType())
		{
			const NodeBoolNot* Sample = static_cast<const NodeBoolNot*>(Untyped.get());
			GenerateBool_Not(Result, Options, Sample);
		}
		else if (Untyped->GetType() == NodeBoolAnd::GetStaticType())
		{
			const NodeBoolAnd* From = static_cast<const NodeBoolAnd*>(Untyped.get());
			GenerateBool_And(Result, Options, From);
		}
		else if (Untyped->GetType() == NodeBoolOr::GetStaticType())
		{
			const NodeBoolOr* From = static_cast<const NodeBoolOr*>(Untyped.get());
			GenerateBool_Or(Result, Options, From);
		}
		else if (Untyped->GetType() == NodeBoolIsSkeletalMeshObjectNull::GetStaticType())
		{
			const NodeBoolIsSkeletalMeshObjectNull* From = static_cast<const NodeBoolIsSkeletalMeshObjectNull*>(Untyped.get());
			GenerateBool_IsSkeletalMeshObjectNull(Result, Options, From);
		}
		else if (Untyped->GetType() == NodeBoolIsImageObjectNull::GetStaticType())
		{
			const NodeBoolIsImageObjectNull* From = static_cast<const NodeBoolIsImageObjectNull*>(Untyped.get());
			GenerateBool_IsImageObjectNull(Result, Options, From);
		}
		else if (Untyped->GetType() == NodeBoolIsMaterialObjectNull::GetStaticType())
		{
			const NodeBoolIsMaterialObjectNull* From = static_cast<const NodeBoolIsMaterialObjectNull*>(Untyped.get());
			GenerateBool_IsMaterialObjectNull(Result, Options, From);
		}
		else
		{
			check(false);
		}

		// Cache the result
		Result = GeneratedBools.FindOrAdd(Key, Result);
	}


	void CodeGenerator::GenerateBool_Constant(FBoolGenerationResult& result, const FGenericGenerationOptions& Options, const Ptr<const NodeBoolConstant>& Node)
	{
		result.op = new ASTOpConstantBool(Node->Value);
	}


	void CodeGenerator::GenerateBool_Parameter(FBoolGenerationResult& result, const FGenericGenerationOptions& Options, const Ptr<const NodeBoolParameter>& Node)
	{
		Ptr<ASTOpParameter> op;

		// This can run in any thread.
		Ptr<ASTOpParameter>* Found;
		{
			UE::TUniqueLock Lock(FirstPass.ParameterNodes.Mutex);

			Found = FirstPass.ParameterNodes.GenericParametersCache.Find(Node);
			if (!Found)
			{
				FParameterDesc param;
				param.Name = Node->Name;
				bool bParseOk = FGuid::Parse(Node->UID, param.UID);
				check(bParseOk);
				param.Type = EParameterType::Bool;
				param.DefaultValue.Set<FParamBoolType>(Node->DefaultValue);

				op = new ASTOpParameter();
				op->Type = EOpType::BO_PARAMETER;
				op->Parameter = param;

				FirstPass.ParameterNodes.GenericParametersCache.Add(Node, op);
			}
			else
			{
				op = *Found;
			}
		}

		result.op = op;
	}


	void CodeGenerator::GenerateBool_Not(FBoolGenerationResult& result, const FGenericGenerationOptions& Options, const Ptr<const NodeBoolNot>& Node)
	{
		Ptr<ASTOpBoolNot> op = new ASTOpBoolNot();

		FBoolGenerationResult ChildResult;
		GenerateBool(ChildResult, Options, Node->Source);
		op->A = ChildResult.op;

		result.op = op;
	}


	void CodeGenerator::GenerateBool_And(FBoolGenerationResult& result, const FGenericGenerationOptions& Options, const Ptr<const NodeBoolAnd>& Node)
	{
		Ptr<ASTOpBoolAnd> op = new ASTOpBoolAnd;

		FBoolGenerationResult ChildResult;
		GenerateBool(ChildResult, Options, Node->A);
		op->A = ChildResult.op;

		GenerateBool(ChildResult, Options, Node->B);
		op->B = ChildResult.op;

		result.op = op;
	}
	
	void CodeGenerator::GenerateBool_Or(FBoolGenerationResult& result, const FGenericGenerationOptions& Options, const Ptr<const NodeBoolOr>& Node)
	{
		Ptr<ASTOpBoolOr> op = new ASTOpBoolOr;

		FBoolGenerationResult ChildResult;
		GenerateBool(ChildResult, Options, Node->A);
		op->A = ChildResult.op;

		GenerateBool(ChildResult, Options, Node->B);
		op->B = ChildResult.op;

		result.op = op;
	}

	void CodeGenerator::GenerateBool_IsSkeletalMeshObjectNull(FBoolGenerationResult& Result, const FGenericGenerationOptions& Options, const Ptr<const NodeBoolIsSkeletalMeshObjectNull>& Node)
	{
		FSkeletalMeshObjectGenerationResult ObjectResult;
		const FSkeletalMeshGenerationOptions ObjectOptions(Options, nullptr);
		GenerateSkeletalMeshObject(ObjectResult, ObjectOptions, Node->Object);

		GenerateBool_IsStrongObjectNull(Result, ObjectResult.SkeletalMeshOp, Node->GetMessageContext());
	}

	void CodeGenerator::GenerateBool_IsImageObjectNull(FBoolGenerationResult& Result, const FGenericGenerationOptions& Options, const Ptr<const NodeBoolIsImageObjectNull>& Node)
	{
		FImageGenerationOptions ObjectOptions(-1, -1);
		ObjectOptions.GenericOptions = Options;
		const Ptr<ASTOp> ObjectOp = GenerateImageObject(ObjectOptions, Node->Object.get());

		GenerateBool_IsStrongObjectNull(Result, ObjectOp, Node->GetMessageContext());
	}

	void CodeGenerator::GenerateBool_IsMaterialObjectNull(FBoolGenerationResult& Result, const FGenericGenerationOptions& Options, const Ptr<const NodeBoolIsMaterialObjectNull>& Node)
	{
		FMaterialObjectGenerationResult ObjectResult;
		GenerateMaterialObject(ObjectResult, Options, Node->Object);

		GenerateBool_IsStrongObjectNull(Result, ObjectResult.MaterialObjectOp, Node->GetMessageContext());
	}

	void CodeGenerator::GenerateBool_IsStrongObjectNull(FBoolGenerationResult& Result, const Ptr<ASTOp>& ObjectOp, const void* MessageContext)
	{
		// Without an object op the runtime would have no object to check
		if (!ObjectOp)
		{
			Result.op = GenerateMissingBoolCode(TEXT("Is Null object"), true, MessageContext);
			return;
		}

		Ptr<ASTOpBoolIsStrongObjectNull> IsNullASTOp = new ASTOpBoolIsStrongObjectNull;
		IsNullASTOp->Object = ObjectOp;

		Result.op = IsNullASTOp;
	}

}
