// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpAnimClassSkeletalMeshObjectBreak.h"

#include "MuR/Model.h"
#include "MuR/Types.h"


namespace UE::Mutable::Private
{
	ASTOpAnimClassSkeletalMeshObjectBreak::ASTOpAnimClassSkeletalMeshObjectBreak()
		: SkeletalMeshObject(this)
	{
	}


	ASTOpAnimClassSkeletalMeshObjectBreak::~ASTOpAnimClassSkeletalMeshObjectBreak()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}


	bool ASTOpAnimClassSkeletalMeshObjectBreak::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpAnimClassSkeletalMeshObjectBreak* Other = static_cast<const ASTOpAnimClassSkeletalMeshObjectBreak*>(&OtherUntyped);
			return SkeletalMeshObject == Other->SkeletalMeshObject;
		}

		return false;
	}


	uint32 ASTOpAnimClassSkeletalMeshObjectBreak::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(SkeletalMeshObject));

		return Result;
	}


	Ptr<ASTOp> ASTOpAnimClassSkeletalMeshObjectBreak::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpAnimClassSkeletalMeshObjectBreak> New = new ASTOpAnimClassSkeletalMeshObjectBreak();

		New->SkeletalMeshObject = MapChild(SkeletalMeshObject.child());

		return New;
	}


	void ASTOpAnimClassSkeletalMeshObjectBreak::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(SkeletalMeshObject);
	}


	void ASTOpAnimClassSkeletalMeshObjectBreak::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (LinkedAddress)
		{
			return;
		}

		FOperation::FAnimClassSkeletalMeshObjectBreakArgs Args;
		FMemory::Memzero(Args);

		if (SkeletalMeshObject)
		{
			Args.SkeletalMeshObject = SkeletalMeshObject->LinkedAddress;
		}

		++Program.NumOps;
		LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

		AppendCode(Program.ByteCode, GetOpType());
		AppendCode(Program.ByteCode, Args);
	}
}
