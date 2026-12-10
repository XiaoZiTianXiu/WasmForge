// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpAddSkeletalMesh.h"

#include "ASTOpConditional.h"
#include "HAL/PlatformMath.h"
#include "MuR/Model.h"
#include "MuT/CodeOptimiser.h"


namespace UE::Mutable::Private
{
	ASTOpAddSkeletalMesh::ASTOpAddSkeletalMesh() :
		Instance(this),
		SkeletalMesh(this)
	{
	}


	ASTOpAddSkeletalMesh::~ASTOpAddSkeletalMesh()
	{
		RemoveChildren();
	}


	EOpType ASTOpAddSkeletalMesh::GetOpType() const
	{
		return Type;
	}


	bool ASTOpAddSkeletalMesh::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpAddSkeletalMesh* Other = static_cast<const ASTOpAddSkeletalMesh*>(&OtherUntyped);
			return Instance == Other->Instance && SkeletalMesh == Other->SkeletalMesh;
		}

		return false;
	}

		
	uint32 ASTOpAddSkeletalMesh::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());
		
		Result = HashCombineFast(Result, GetTypeHash(Instance));
		Result = HashCombineFast(Result, GetTypeHash(SkeletalMesh));
		
		return Result;
	}

		
	Ptr<ASTOp> ASTOpAddSkeletalMesh::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpAddSkeletalMesh> New = new ASTOpAddSkeletalMesh();

		New->Instance = MapChild(Instance.child());
		New->SkeletalMesh = MapChild(SkeletalMesh.child());

		return New;
	}

	void ASTOpAddSkeletalMesh::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(Instance);
		Func(SkeletalMesh);
	}
		

	void ASTOpAddSkeletalMesh::Link(FProgram& Program, FLinkerOptions*)
	{
		if (LinkedAddress)
		{
			return;
		}

		FOperation::InstanceAddArgs Args;
		FMemory::Memzero(Args);

		if (Instance)
		{
			Args.instance = Instance->LinkedAddress;
		}

		if (SkeletalMesh)
		{
			Args.value = SkeletalMesh->LinkedAddress;
			
			SubtreeRelevantParametersVisitorAST FullVisitor;
			FullVisitor.Run(SkeletalMesh.child());
			Program.RelevantParameterList.Add(SkeletalMesh->LinkedAddress, Program.AddParameterList(FullVisitor.Parameters));
			
			// Geometry only.
			SubtreeResourceRelevantParametersVisitorAST GeometryVisitor;
			GeometryVisitor.Run(SkeletalMesh.child());
			Program.PartialRelevantParameterList.Add(SkeletalMesh->LinkedAddress, Program.AddParameterList(GeometryVisitor.Parameters));
		}
		
		++Program.NumOps;
		LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

		AppendCode(Program.ByteCode, GetOpType());
		AppendCode(Program.ByteCode, Args);
	}
}
