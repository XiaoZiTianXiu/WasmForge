// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpAnimClassToMutable.h"

#include "MuR/Model.h"
#include "MuR/Types.h"


namespace UE::Mutable::Private
{
	ASTOpAnimClassToMutable::ASTOpAnimClassToMutable()
		: Object(this)
	{
	}

	
	ASTOpAnimClassToMutable::~ASTOpAnimClassToMutable()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}
	

	bool ASTOpAnimClassToMutable::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpAnimClassToMutable* Other = static_cast<const ASTOpAnimClassToMutable*>(&OtherUntyped);
			return Object == Other->Object;
		}

		return false;
	}

	
	void ASTOpAnimClassToMutable::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(Object);
	}

	
	UE::Mutable::Private::Ptr<ASTOp> ASTOpAnimClassToMutable::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpAnimClassToMutable> New = new ASTOpAnimClassToMutable();
		New->Object = MapChild(Object.child());

		return New;
	}

	
	EOpType ASTOpAnimClassToMutable::GetOpType() const
	{
		return EOpType::AC_TOMUTABLE;
	}

	
	uint32 ASTOpAnimClassToMutable::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());
		Result = HashCombineFast(Result, GetTypeHash(Object));

		return Result;
	}

	
	void ASTOpAnimClassToMutable::Assert()
	{
		ASTOp::Assert();
	}

	
	void ASTOpAnimClassToMutable::Link(FProgram& Program, FLinkerOptions*)
	{
		if (LinkedAddress)
		{
			return;
		}
		
		FOperation::FAnimClassConvertArgs Args;
		FMemory::Memzero(Args);

		Args.Object = Object ? Object->LinkedAddress : 0;

		++Program.NumOps;
		LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

		AppendCode(Program.ByteCode, GetOpType());
		AppendCode(Program.ByteCode, Args);
	}
}
