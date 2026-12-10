// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpAnimClassSkeletalMeshBreak.h"

#include "MuR/Model.h"
#include "MuR/Types.h"


namespace UE::Mutable::Private
{
	ASTOpAnimClassSkeletalMeshBreak::ASTOpAnimClassSkeletalMeshBreak()
		: SkeletalMesh(this)
	{
	}


	ASTOpAnimClassSkeletalMeshBreak::~ASTOpAnimClassSkeletalMeshBreak()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}


	bool ASTOpAnimClassSkeletalMeshBreak::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpAnimClassSkeletalMeshBreak* Other = static_cast<const ASTOpAnimClassSkeletalMeshBreak*>(&OtherUntyped);
			return SkeletalMesh == Other->SkeletalMesh;
		}

		return false;
	}


	uint32 ASTOpAnimClassSkeletalMeshBreak::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(SkeletalMesh));

		return Result;
	}


	Ptr<ASTOp> ASTOpAnimClassSkeletalMeshBreak::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpAnimClassSkeletalMeshBreak> New = new ASTOpAnimClassSkeletalMeshBreak();

		New->SkeletalMesh = MapChild(SkeletalMesh.child());

		return New;
	}


	void ASTOpAnimClassSkeletalMeshBreak::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(SkeletalMesh);
	}


	void ASTOpAnimClassSkeletalMeshBreak::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (LinkedAddress)
		{
			return;
		}

		FOperation::FAnimClassSkeletalMeshBreakArgs Args;
		FMemory::Memzero(Args);

		if (SkeletalMesh)
		{
			Args.SkeletalMesh = SkeletalMesh->LinkedAddress;
		}

		++Program.NumOps;
		LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

		AppendCode(Program.ByteCode, GetOpType());
		AppendCode(Program.ByteCode, Args);
	}
}
