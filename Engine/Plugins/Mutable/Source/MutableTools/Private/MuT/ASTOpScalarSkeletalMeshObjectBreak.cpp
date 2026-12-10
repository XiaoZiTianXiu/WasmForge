// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ASTOpScalarSkeletalMeshObjectBreak.h"


namespace UE::Mutable::Private
{
	ASTOpScalarSkeletalMeshObjectBreak::ASTOpScalarSkeletalMeshObjectBreak()
	: SkeletalMeshObject(this)
	{
		
	}

	ASTOpScalarSkeletalMeshObjectBreak::~ASTOpScalarSkeletalMeshObjectBreak()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}

	EOpType ASTOpScalarSkeletalMeshObjectBreak::GetOpType() const
	{
		return EOpType::SC_SKELETALMESHOBJECT_BREAK;
	}

	uint32 ASTOpScalarSkeletalMeshObjectBreak::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(SkeletalMeshObject));
		
		return Result;
	}

	void ASTOpScalarSkeletalMeshObjectBreak::ForEachChild(const TFunctionRef<void(ASTChild&)> F)
	{
		F(SkeletalMeshObject);
	}

	bool ASTOpScalarSkeletalMeshObjectBreak::IsEqual(const ASTOp& InOtherUUntyped) const
	{
		if (InOtherUUntyped.GetOpType() == GetOpType())
		{
			const ASTOpScalarSkeletalMeshObjectBreak* Other = static_cast<const ASTOpScalarSkeletalMeshObjectBreak*>(&InOtherUUntyped);
			return SkeletalMeshObject == Other->SkeletalMeshObject;
		}

		return false;
	}

	Ptr<ASTOp> ASTOpScalarSkeletalMeshObjectBreak::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpScalarSkeletalMeshObjectBreak> New = new ASTOpScalarSkeletalMeshObjectBreak();
		New->SkeletalMeshObject = MapChild(SkeletalMeshObject.child());
		
		return New;
	}

	void ASTOpScalarSkeletalMeshObjectBreak::Link(FProgram& Program, FLinkerOptions* LinkerOptions)
	{
		// Already linked?
		if (LinkedAddress)
		{
			return;
		}
		
		FOperation::ScalarSkeletalMeshObjectBreakArgs Args;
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


