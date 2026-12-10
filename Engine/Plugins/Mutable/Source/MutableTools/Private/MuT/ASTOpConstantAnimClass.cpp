// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpConstantAnimClass.h"

#include "HAL/UnrealMemory.h"
#include "MuR/Model.h"


namespace UE::Mutable::Private
{
	bool ASTOpConstantAnimClass::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpConstantAnimClass* Other = static_cast<const ASTOpConstantAnimClass*>(&OtherUntyped);
			return AnimClassId == Other->AnimClassId;
		}

		return false;
	}


	Ptr<ASTOp> ASTOpConstantAnimClass::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpConstantAnimClass> Result = new ASTOpConstantAnimClass();
		Result->AnimClassId = AnimClassId;

		return Result;
	}


	uint32 ASTOpConstantAnimClass::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(AnimClassId));

		return Result;
	}


	void ASTOpConstantAnimClass::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (LinkedAddress)
		{
			return;
		}
		
		FOperation::FAnimClassConstantArgs Args;
		FMemory::Memzero(Args);

		Args.AnimClassId = AnimClassId;

		++Program.NumOps;
		LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

		AppendCode(Program.ByteCode, GetOpType());
		AppendCode(Program.ByteCode, Args);
	}
}
