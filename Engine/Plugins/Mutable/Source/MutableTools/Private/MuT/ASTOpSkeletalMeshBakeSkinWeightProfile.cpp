// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpSkeletalMeshBakeSkinWeightProfile.h"

namespace UE::Mutable::Private
{

	ASTOpSkeletalMeshBakeSkinWeightProfile::ASTOpSkeletalMeshBakeSkinWeightProfile()
		: Source(this)
	{
	}


	ASTOpSkeletalMeshBakeSkinWeightProfile::~ASTOpSkeletalMeshBakeSkinWeightProfile()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}


	bool ASTOpSkeletalMeshBakeSkinWeightProfile::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpSkeletalMeshBakeSkinWeightProfile* Other = static_cast<const ASTOpSkeletalMeshBakeSkinWeightProfile*>(&OtherUntyped);
			return ProfileName == Other->ProfileName && Source == Other->Source;
		}

		return false;
	}


	Ptr<ASTOp> ASTOpSkeletalMeshBakeSkinWeightProfile::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpSkeletalMeshBakeSkinWeightProfile> New = new ASTOpSkeletalMeshBakeSkinWeightProfile();
		New->ProfileName = ProfileName;
		New->Source = MapChild(Source.child());

		return New;
	}


	void ASTOpSkeletalMeshBakeSkinWeightProfile::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(Source);
	}


	uint32 ASTOpSkeletalMeshBakeSkinWeightProfile::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(ProfileName));
		Result = HashCombineFast(Result, GetTypeHash(Source));

		return Result;
	}


	void ASTOpSkeletalMeshBakeSkinWeightProfile::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (!LinkedAddress)
		{
			FOperation::FSkeletalMeshBakeSkinWeightProfileArgs Args;
			FMemory::Memzero(Args);

			Args.Source = Source ? Source->LinkedAddress : 0;
			Args.ProfileName = Program.AddConstant(ProfileName);

			++Program.NumOps;
			LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());
			AppendCode(Program.ByteCode, GetOpType());
			AppendCode(Program.ByteCode, Args);
		}
	}


	FSourceDataDescriptor ASTOpSkeletalMeshBakeSkinWeightProfile::GetSourceDataDescriptor(FGetSourceDataDescriptorContext* Context) const
	{
		if (Source)
		{
			return Source->GetSourceDataDescriptor(Context);
		}

		return {};
	}
}
