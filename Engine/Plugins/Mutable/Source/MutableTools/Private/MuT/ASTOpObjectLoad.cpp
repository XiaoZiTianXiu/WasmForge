// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpObjectLoad.h"

#include "MuR/Model.h"
#include "MuR/Types.h"


namespace UE::Mutable::Private
{
	ASTOpObjectLoad::ASTOpObjectLoad()
		: SoftObject(this)
	{
	}

	ASTOpObjectLoad::~ASTOpObjectLoad()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}

	bool ASTOpObjectLoad::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpObjectLoad* Other = static_cast<const ASTOpObjectLoad*>(&OtherUntyped);
			return SoftObject == Other->SoftObject;
		}

		return false;
	}

	void ASTOpObjectLoad::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(SoftObject);
	}

	UE::Mutable::Private::Ptr<ASTOp> ASTOpObjectLoad::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpObjectLoad> New = new ASTOpObjectLoad();
		New->SoftObject = MapChild(SoftObject.child());

		return New;
	}

	EOpType ASTOpObjectLoad::GetOpType() const 
	{ 
		return EOpType::HO_LOAD;
	}

	uint32 ASTOpObjectLoad::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());
		Result = HashCombineFast(Result, GetTypeHash(SoftObject));

		return Result;
	}

	void ASTOpObjectLoad::Assert()
	{
		ASTOp::Assert();
	}

	void ASTOpObjectLoad::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (!LinkedAddress)
		{
			FOperation::FObjectLoadArgs Args;
			FMemory::Memzero(Args);

			Args.SoftObject = SoftObject ? SoftObject->LinkedAddress : 0;

			++Program.NumOps;
			LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

			AppendCode(Program.ByteCode, GetOpType());
			AppendCode(Program.ByteCode, Args);
		}
	}
}
