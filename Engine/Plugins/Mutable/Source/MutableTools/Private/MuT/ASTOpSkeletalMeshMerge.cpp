// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpSkeletalMeshMerge.h"

#include "CodeOptimiser.h"
#include "MuR/Model.h"
#include "MuR/RefCounted.h"


namespace UE::Mutable::Private
{
	ASTOpSkeletalMeshMerge::ASTOpSkeletalMeshMerge()
		: BaseMesh(this)
		, AddedMesh(this)
	{
	}
	

	ASTOpSkeletalMeshMerge::~ASTOpSkeletalMeshMerge()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}

	
	EOpType ASTOpSkeletalMeshMerge::GetOpType() const
	{
		return EOpType::SK_MERGE;
	}


	bool ASTOpSkeletalMeshMerge::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpSkeletalMeshMerge* Other = static_cast<const ASTOpSkeletalMeshMerge*>(&OtherUntyped);
			return BaseMesh == Other->BaseMesh &&
				AddedMesh == Other->AddedMesh &&
				bBakeAddedOverlayMaterial == Other->bBakeAddedOverlayMaterial;
		}
		return false;
	}


	uint32 ASTOpSkeletalMeshMerge::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());
		
		Result = HashCombineFast(Result, GetTypeHash(BaseMesh));
		Result = HashCombineFast(Result, GetTypeHash(AddedMesh));
		Result = HashCombineFast(Result, GetTypeHash(bBakeAddedOverlayMaterial));
		
		return Result;
	}


	Ptr<ASTOp> ASTOpSkeletalMeshMerge::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpSkeletalMeshMerge> New = new ASTOpSkeletalMeshMerge();
		New->BaseMesh = MapChild(BaseMesh.child());
		New->AddedMesh = MapChild(AddedMesh.child());
		New->bBakeAddedOverlayMaterial = bBakeAddedOverlayMaterial;
		return New;
	}


	void ASTOpSkeletalMeshMerge::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(BaseMesh);
		Func(AddedMesh);
	}


	void ASTOpSkeletalMeshMerge::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (LinkedAddress)
		{
			return;
		}

		FOperation::FSkeletalMeshMergeArgs Args;
		FMemory::Memzero(Args);
		
		if (BaseMesh)
		{
			Args.BaseMesh = BaseMesh->LinkedAddress;
		}

		if (AddedMesh)
		{
			Args.AddedMesh = AddedMesh->LinkedAddress;
		}

		Args.bBakeAddedOverlayMaterial = bBakeAddedOverlayMaterial ? 1 : 0;
		
		++Program.NumOps;
		LinkedAddress = MakeProgramAddress(GetOpType(), (FOperation::ADDRESS)Program.ByteCode.Num());
		
		AppendCode(Program.ByteCode, GetOpType()); 
		AppendCode(Program.ByteCode, Args);
	}


	Ptr<ASTOp> ASTOpSkeletalMeshMerge::OptimiseSemantic(const FModelOptimizationOptions&, int32 Pass) const
	{
		if (!AddedMesh)
		{
			return BaseMesh.child();
		}

		if (!BaseMesh)
		{
			return AddedMesh.child();
		}

		return nullptr;
	}
}
