// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpSkeletalMeshRemapUVs.h"

#include "MuR/Model.h"
#include "MuR/Types.h"


namespace UE::Mutable::Private
{
	ASTOpSkeletalMeshRemapUVs::ASTOpSkeletalMeshRemapUVs()
		: Source(this)
	{
	}


	ASTOpSkeletalMeshRemapUVs::~ASTOpSkeletalMeshRemapUVs()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}


	bool ASTOpSkeletalMeshRemapUVs::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpSkeletalMeshRemapUVs* Other = static_cast<const ASTOpSkeletalMeshRemapUVs*>(&OtherUntyped);
			return Source == Other->Source &&
				FMemory::Memcmp(UVSources, Other->UVSources, sizeof(UVSources)) == 0;
		}

		return false;
	}


	uint32 ASTOpSkeletalMeshRemapUVs::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(Source));
		for (const int8 UVSource : UVSources)
		{
			Result = HashCombineFast(Result, GetTypeHash(UVSource));
		}

		return Result;
	}


	Ptr<ASTOp> ASTOpSkeletalMeshRemapUVs::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpSkeletalMeshRemapUVs> New = new ASTOpSkeletalMeshRemapUVs();

		New->Source = MapChild(Source.child());
		FMemory::Memcpy(New->UVSources, UVSources, sizeof(UVSources));

		return New;
	}


	void ASTOpSkeletalMeshRemapUVs::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(Source);
	}


	void ASTOpSkeletalMeshRemapUVs::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (LinkedAddress)
		{
			return;
		}

		FOperation::FSkeletalMeshRemapUVsArgs Args;
		FMemory::Memzero(Args);

		if (Source)
		{
			Args.Source = Source->LinkedAddress;
		}

		FMemory::Memcpy(Args.UVSources, UVSources, sizeof(UVSources));

		++Program.NumOps;
		LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

		AppendCode(Program.ByteCode, GetOpType());
		AppendCode(Program.ByteCode, Args);
	}


	FSourceDataDescriptor ASTOpSkeletalMeshRemapUVs::GetSourceDataDescriptor(FGetSourceDataDescriptorContext* Context) const
	{
		if (Source)
		{
			return Source->GetSourceDataDescriptor(Context);
		}

		return {};
	}


	ASTOp::EClosedMeshTest ASTOpSkeletalMeshRemapUVs::IsClosedMesh(TMap<const ASTOp*, EClosedMeshTest>* Cache) const
	{
		if (Source)
		{
			return Source->IsClosedMesh(Cache);
		}

		return EClosedMeshTest::Unknown;
	}
}
