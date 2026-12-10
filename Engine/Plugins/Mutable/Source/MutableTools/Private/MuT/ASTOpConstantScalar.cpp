// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpConstantScalar.h"

#include "HAL/PlatformMath.h"
#include "MuR/Model.h"
#include "MuR/RefCounted.h"
#include "MuR/Types.h"


namespace UE::Mutable::Private
{

	ASTOpConstantScalar::ASTOpConstantScalar(float InValue)
	{
		Value = InValue;
	}


	void ASTOpConstantScalar::ForEachChild(const TFunctionRef<void(ASTChild&)>)
	{
	}


	bool ASTOpConstantScalar::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpConstantScalar* other = static_cast<const ASTOpConstantScalar*>(&OtherUntyped);

			// HACK: We encode an invalid value (Nan) for table option "None".
			// This nan comparison is needed because some compilers will return that 0.0f is equal to Nan...
			if (FMath::IsNaN(Value) || FMath::IsNaN(other->Value))
			{
				return FMath::IsNaN(Value) == FMath::IsNaN(other->Value);
			}

			return Value == other->Value;
		}
		return false;
	}


	uint32 ASTOpConstantScalar::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(Value));
		
		return Result;
	}


	UE::Mutable::Private::Ptr<ASTOp> ASTOpConstantScalar::Clone(MapChildFuncRef) const
	{
		Ptr<ASTOpConstantScalar> New = new ASTOpConstantScalar();
		New->Value = Value;
		return New;
	}


	void ASTOpConstantScalar::Link(FProgram& Program, FLinkerOptions*)
	{
		if (!LinkedAddress)
		{
			FOperation::ScalarConstantArgs Args;
			FMemory::Memzero(Args);
			Args.Value = Value;

			++Program.NumOps;
			LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());
			
			AppendCode(Program.ByteCode, GetOpType());
			AppendCode(Program.ByteCode, Args);
		}
	}


	int32 ASTOpConstantScalar::EvaluateInt(ASTOpList&, bool& bOutUnknown) const
	{
		bOutUnknown =  false;
		return Value;
	}

}
