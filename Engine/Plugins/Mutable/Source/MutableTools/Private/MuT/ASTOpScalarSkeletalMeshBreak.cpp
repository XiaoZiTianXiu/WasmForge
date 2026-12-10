// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ASTOpScalarSkeletalMeshBreak.h"


namespace UE::Mutable::Private
{
	ASTOpScalarSkeletalMeshBreak::ASTOpScalarSkeletalMeshBreak()
	: SkeletalMesh(this)
	{
		
	}

	ASTOpScalarSkeletalMeshBreak::~ASTOpScalarSkeletalMeshBreak()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}

	EOpType ASTOpScalarSkeletalMeshBreak::GetOpType() const
	{
		return EOpType::SC_SKELETALMESH_BREAK;
	}

	uint32 ASTOpScalarSkeletalMeshBreak::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(SkeletalMesh));
		
		return Result;
	}

	void ASTOpScalarSkeletalMeshBreak::ForEachChild(const TFunctionRef<void(ASTChild&)> F)
	{
		F(SkeletalMesh);
	}

	bool ASTOpScalarSkeletalMeshBreak::IsEqual(const ASTOp& InOtherUUntyped) const
	{
		if (InOtherUUntyped.GetOpType() == GetOpType())
		{
			const ASTOpScalarSkeletalMeshBreak* Other = static_cast<const ASTOpScalarSkeletalMeshBreak*>(&InOtherUUntyped);
			return SkeletalMesh == Other->SkeletalMesh;
		}

		return false;
	}

	Ptr<ASTOp> ASTOpScalarSkeletalMeshBreak::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpScalarSkeletalMeshBreak> New = new ASTOpScalarSkeletalMeshBreak();
		New->SkeletalMesh = MapChild(SkeletalMesh.child());
		
		return New;
	}

	void ASTOpScalarSkeletalMeshBreak::Link(FProgram& Program, FLinkerOptions* LinkerOptions)
	{
		// Already linked?
		if (LinkedAddress)
		{
			return;
		}
		
		FOperation::ScalarSkeletalMeshBreakArgs Args;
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


