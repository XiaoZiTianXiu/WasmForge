// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpSkeletalMeshCollapseMeshSections.h"

#include "MuR/Model.h"
#include "MuR/Types.h"


namespace UE::Mutable::Private
{
	ASTOpSkeletalMeshCollapseMeshSections::ASTOpSkeletalMeshCollapseMeshSections()
		: Source(this)
	{
	}


	ASTOpSkeletalMeshCollapseMeshSections::~ASTOpSkeletalMeshCollapseMeshSections()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}


	bool ASTOpSkeletalMeshCollapseMeshSections::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpSkeletalMeshCollapseMeshSections* Other = static_cast<const ASTOpSkeletalMeshCollapseMeshSections*>(&OtherUntyped);
			return Source == Other->Source;
		}

		return false;
	}


	uint32 ASTOpSkeletalMeshCollapseMeshSections::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(Source));

		return Result;
	}


	Ptr<ASTOp> ASTOpSkeletalMeshCollapseMeshSections::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpSkeletalMeshCollapseMeshSections> New = new ASTOpSkeletalMeshCollapseMeshSections();

		New->Source = MapChild(Source.child());

		return New;
	}


	void ASTOpSkeletalMeshCollapseMeshSections::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(Source);
	}


	void ASTOpSkeletalMeshCollapseMeshSections::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (LinkedAddress)
		{
			return;
		}

		FOperation::FSkeletalMeshCollapseMeshSectionsArgs Args;
		FMemory::Memzero(Args);

		if (Source)
		{
			Args.Source = Source->LinkedAddress;
		}

		++Program.NumOps;
		LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

		AppendCode(Program.ByteCode, GetOpType());
		AppendCode(Program.ByteCode, Args);
	}


	FSourceDataDescriptor ASTOpSkeletalMeshCollapseMeshSections::GetSourceDataDescriptor(FGetSourceDataDescriptorContext* Context) const
	{
		if (Source)
		{
			return Source->GetSourceDataDescriptor(Context);
		}

		return {};
	}


	ASTOp::EClosedMeshTest ASTOpSkeletalMeshCollapseMeshSections::IsClosedMesh(TMap<const ASTOp*, EClosedMeshTest>* Cache) const
	{
		if (Source)
		{
			return Source->IsClosedMesh(Cache);
		}

		return EClosedMeshTest::Unknown;
	}
}
