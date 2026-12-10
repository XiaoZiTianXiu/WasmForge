// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpConstantPrimitive.h"

namespace UE::Mutable::Private
{

ASTOpConstantPrimitive::ASTOpConstantPrimitive()
{
}

uint32 ASTOpConstantPrimitive::Hash() const
{
	uint32 Result = GetTypeHash(GetOpType());

	Result = HashCombineFast(Result, ComputeHash(Value));
	
	return Result;
}

bool ASTOpConstantPrimitive::IsEqual(const ASTOp& OtherUntyped) const
{
	if (OtherUntyped.GetOpType() == GetOpType())
	{
		const ASTOpConstantPrimitive* Other = static_cast<const ASTOpConstantPrimitive*>(&OtherUntyped);

		return EqualCompare(Value, Other->Value);
	}
	
	return false;
}

Ptr<UE::Mutable::Private::ASTOp> ASTOpConstantPrimitive::Clone(MapChildFuncRef MapChild) const
{
	Ptr<ASTOpConstantPrimitive> New = new ASTOpConstantPrimitive();
	New->Value = Value;

	return New;
}

void UE::Mutable::Private::ASTOpConstantPrimitive::Link(FProgram& Program, FLinkerOptions* Options)
{
	if (!LinkedAddress)
	{
		FOperation::PrimitiveExprConstantArgs Args;
		FMemory::Memzero(Args);
		Args.Value = Program.AddConstant(Value);

		++Program.NumOps;
		LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());
		
		AppendCode(Program.ByteCode, GetOpType());
		AppendCode(Program.ByteCode, Args);
	}
}

}
