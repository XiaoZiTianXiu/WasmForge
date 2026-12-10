// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpSoftObjectConstant.h"

#include "MuR/Model.h"
#include "MuR/Types.h"


namespace UE::Mutable::Private
{
	ASTOpSoftObjectConstant::~ASTOpSoftObjectConstant()
	{
	}

	
	bool ASTOpSoftObjectConstant::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpSoftObjectConstant* Other = static_cast<const ASTOpSoftObjectConstant*>(&OtherUntyped);
			return ObjectId == Other->ObjectId;
		}

		return false;
	}

	
	void ASTOpSoftObjectConstant::ForEachChild(const TFunctionRef<void(ASTChild&)>)
	{
	}

	
	UE::Mutable::Private::Ptr<ASTOp> ASTOpSoftObjectConstant::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpSoftObjectConstant> New = new ASTOpSoftObjectConstant();
		New->ObjectId = ObjectId;

		return New;
	}

	
	EOpType ASTOpSoftObjectConstant::GetOpType() const
	{
		return EOpType::SO_CONSTANT;
	}

	
	uint32 ASTOpSoftObjectConstant::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());
		Result = HashCombineFast(Result, GetTypeHash(ObjectId));

		return Result;
	}

	
	void ASTOpSoftObjectConstant::Assert()
	{
		ASTOp::Assert();
	}

	
	void ASTOpSoftObjectConstant::Link(FProgram& Program, FLinkerOptions*)
	{
		if (LinkedAddress)
		{
			return;
		}
		
		FOperation::FSoftObjectConstantArgs Args;
		FMemory::Memzero(Args);

		Args.ObjectID = ObjectId;

		++Program.NumOps;
		LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

		AppendCode(Program.ByteCode, GetOpType());
		AppendCode(Program.ByteCode, Args);
	}
}
