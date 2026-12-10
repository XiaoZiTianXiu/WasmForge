// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpSkeletalMeshClampLODs.h"

#include "MuR/Model.h"
#include "MuR/Types.h"


namespace UE::Mutable::Private
{
	ASTOpSkeletalMeshClampLODs::ASTOpSkeletalMeshClampLODs()
		: Source(this)
	{
	}


	ASTOpSkeletalMeshClampLODs::~ASTOpSkeletalMeshClampLODs()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}


	bool ASTOpSkeletalMeshClampLODs::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpSkeletalMeshClampLODs* Other = static_cast<const ASTOpSkeletalMeshClampLODs*>(&OtherUntyped);
			return Source == Other->Source &&
				MinLODIndex == Other->MinLODIndex &&
				MaxLODIndex == Other->MaxLODIndex;
		}

		return false;
	}


	uint32 ASTOpSkeletalMeshClampLODs::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(Source));
		Result = HashCombineFast(Result, GetTypeHash(MinLODIndex));
		Result = HashCombineFast(Result, GetTypeHash(MaxLODIndex));

		return Result;
	}


	Ptr<ASTOp> ASTOpSkeletalMeshClampLODs::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpSkeletalMeshClampLODs> New = new ASTOpSkeletalMeshClampLODs();

		New->Source = MapChild(Source.child());
		New->MinLODIndex = MinLODIndex;
		New->MaxLODIndex = MaxLODIndex;

		return New;
	}


	void ASTOpSkeletalMeshClampLODs::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(Source);
	}


	void ASTOpSkeletalMeshClampLODs::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (LinkedAddress)
		{
			return;
		}

		FOperation::FSkeletalMeshClampLODsArgs Args;
		FMemory::Memzero(Args);

		if (Source)
		{
			Args.Source = Source->LinkedAddress;
		}

		Args.MinLODIndex = MinLODIndex;
		Args.MaxLODIndex = MaxLODIndex;

		++Program.NumOps;
		LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

		AppendCode(Program.ByteCode, GetOpType());
		AppendCode(Program.ByteCode, Args);
	}


	FSourceDataDescriptor ASTOpSkeletalMeshClampLODs::GetSourceDataDescriptor(FGetSourceDataDescriptorContext* Context) const
	{
		if (Source)
		{
			return Source->GetSourceDataDescriptor(Context);
		}

		return {};
	}


	ASTOp::EClosedMeshTest ASTOpSkeletalMeshClampLODs::IsClosedMesh(TMap<const ASTOp*, EClosedMeshTest>* Cache) const
	{
		if (Source)
		{
			return Source->IsClosedMesh(Cache);
		}

		return EClosedMeshTest::Unknown;
	}
}
