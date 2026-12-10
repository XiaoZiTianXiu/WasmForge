// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpBoolIsStrongObjectNull.h"
#include "MuT/ASTOpConstantBool.h"

#include "MuR/Model.h"

namespace UE::Mutable::Private
{

	ASTOpBoolIsStrongObjectNull::ASTOpBoolIsStrongObjectNull()
		: Object(this)
	{
	}


	ASTOpBoolIsStrongObjectNull::~ASTOpBoolIsStrongObjectNull()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}


	bool ASTOpBoolIsStrongObjectNull::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpBoolIsStrongObjectNull* Other = static_cast<const ASTOpBoolIsStrongObjectNull*>(&OtherUntyped);
			const bool bAreEqual = Object == Other->Object;
			return bAreEqual;
		}
		return false;
	}


	uint32 ASTOpBoolIsStrongObjectNull::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());
		
		Result = HashCombineFast(Result, GetTypeHash(Object));
		
		return Result;
	}


	Ptr<ASTOp> ASTOpBoolIsStrongObjectNull::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpBoolIsStrongObjectNull> New = new ASTOpBoolIsStrongObjectNull();
		New->Object = MapChild(Object.child());
		return New;
	}
	

	void ASTOpBoolIsStrongObjectNull::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (!LinkedAddress)
		{
			FOperation::BoolIsStrongObjectNullArgs Args;
			FMemory::Memzero(Args);
			
			if (Object)
			{
				Args.Object = Object->LinkedAddress;
			}
			
			++Program.NumOps;
			LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

			AppendCode(Program.ByteCode, GetOpType());
			AppendCode(Program.ByteCode, Args);
		}
	}
	

	void ASTOpBoolIsStrongObjectNull::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(Object);
	}
	

	ASTOp::FBoolEvalResult ASTOpBoolIsStrongObjectNull::EvaluateBool(ASTOpList& Facts, FEvaluateBoolCache* Cache) const
	{
        return BET_UNKNOWN;
	}
}
