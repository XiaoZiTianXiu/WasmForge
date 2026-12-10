// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpSkeletalMeshSetPostProcessAnimClass.h"

#include "MuR/Model.h"
#include "MuR/Types.h"


namespace UE::Mutable::Private
{
	ASTOpSkeletalMeshSetPostProcessAnimClass::ASTOpSkeletalMeshSetPostProcessAnimClass()
		: SkeletalMesh(this)
		, PostProcessAnimClass(this)
	{
	}


	ASTOpSkeletalMeshSetPostProcessAnimClass::~ASTOpSkeletalMeshSetPostProcessAnimClass()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}


	bool ASTOpSkeletalMeshSetPostProcessAnimClass::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpSkeletalMeshSetPostProcessAnimClass* Other = static_cast<const ASTOpSkeletalMeshSetPostProcessAnimClass*>(&OtherUntyped);
			return SkeletalMesh == Other->SkeletalMesh &&
				PostProcessAnimClass == Other->PostProcessAnimClass;
		}

		return false;
	}


	uint32 ASTOpSkeletalMeshSetPostProcessAnimClass::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(SkeletalMesh));
		Result = HashCombineFast(Result, GetTypeHash(PostProcessAnimClass));

		return Result;
	}


	Ptr<ASTOp> ASTOpSkeletalMeshSetPostProcessAnimClass::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpSkeletalMeshSetPostProcessAnimClass> New = new ASTOpSkeletalMeshSetPostProcessAnimClass();

		New->SkeletalMesh = MapChild(SkeletalMesh.child());
		New->PostProcessAnimClass = MapChild(PostProcessAnimClass.child());

		return New;
	}


	void ASTOpSkeletalMeshSetPostProcessAnimClass::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(SkeletalMesh);
		Func(PostProcessAnimClass);
	}


	void ASTOpSkeletalMeshSetPostProcessAnimClass::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (LinkedAddress)
		{
			return;
		}

		FOperation::FSkeletalMeshSetPostProcessAnimClassArgs Args;
		FMemory::Memzero(Args);

		if (SkeletalMesh)
		{
			Args.SkeletalMesh = SkeletalMesh->LinkedAddress;
		}

		if (PostProcessAnimClass)
		{
			Args.PostProcessAnimClass = PostProcessAnimClass->LinkedAddress;
		}

		++Program.NumOps;
		LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

		AppendCode(Program.ByteCode, GetOpType());
		AppendCode(Program.ByteCode, Args);
	}


	FSourceDataDescriptor ASTOpSkeletalMeshSetPostProcessAnimClass::GetSourceDataDescriptor(FGetSourceDataDescriptorContext* Context) const
	{
		if (SkeletalMesh)
		{
			return SkeletalMesh->GetSourceDataDescriptor(Context);
		}

		return {};
	}


	ASTOp::EClosedMeshTest ASTOpSkeletalMeshSetPostProcessAnimClass::IsClosedMesh(TMap<const ASTOp*, EClosedMeshTest>* Cache) const
	{
		if (SkeletalMesh)
		{
			return SkeletalMesh->IsClosedMesh(Cache);
		}

		return EClosedMeshTest::Unknown;
	}
}
