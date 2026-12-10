// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpSkeletalMeshTransformWithBone.h"

#include "ASTOpImageTransform.h"


UE::Mutable::Private::ASTOpSkeletalMeshTransformWithBone::ASTOpSkeletalMeshTransformWithBone()
	: SourceSkeletalMesh(this)
	, Matrix(this)
{
}


UE::Mutable::Private::ASTOpSkeletalMeshTransformWithBone::~ASTOpSkeletalMeshTransformWithBone()
{
	// Explicit call needed to avoid recursive destruction
	ASTOp::RemoveChildren();
}

UE::Mutable::Private::EOpType UE::Mutable::Private::ASTOpSkeletalMeshTransformWithBone::GetOpType() const
{
	return EOpType::SK_TRANSFORMWITHBONE;
}


uint32 UE::Mutable::Private::ASTOpSkeletalMeshTransformWithBone::Hash() const
{
	uint32 Result = GetTypeHash(GetOpType());
	
	Result = HashCombineFast(Result, GetTypeHash(SourceSkeletalMesh));
	Result = HashCombineFast(Result, GetTypeHash(Matrix));
	Result = HashCombineFast(Result, GetTypeHash(BoneName));
	Result = HashCombineFast(Result, GetTypeHash(ThresholdFactor));
	Result = HashCombineFast(Result, GetTypeHash(bTransformBonePose));

	return Result;
}


bool UE::Mutable::Private::ASTOpSkeletalMeshTransformWithBone::IsEqual(const ASTOp& OtherUntyped) const
{
	if (GetOpType() == OtherUntyped.GetOpType())
	{
		const ASTOpSkeletalMeshTransformWithBone& Other = static_cast<const ASTOpSkeletalMeshTransformWithBone&>(OtherUntyped);
		return SourceSkeletalMesh == Other.SourceSkeletalMesh &&
			BoneName == Other.BoneName &&
			Matrix == Other.Matrix &&
			ThresholdFactor == Other.ThresholdFactor &&
			bTransformBonePose == Other.bTransformBonePose;
	}
	
	return false;
}


UE::Mutable::Private::Ptr<UE::Mutable::Private::ASTOp> UE::Mutable::Private::ASTOpSkeletalMeshTransformWithBone::Clone(MapChildFuncRef MapChild) const
{
	Ptr<ASTOpSkeletalMeshTransformWithBone> NewASTOp = new ASTOpSkeletalMeshTransformWithBone();
	
	NewASTOp->SourceSkeletalMesh = MapChild(SourceSkeletalMesh.child());
	NewASTOp->Matrix = MapChild(Matrix.child());
	NewASTOp->BoneName = BoneName;
	NewASTOp->ThresholdFactor = ThresholdFactor;
	NewASTOp->bTransformBonePose = bTransformBonePose;

	return NewASTOp;
}

void UE::Mutable::Private::ASTOpSkeletalMeshTransformWithBone::ForEachChild(const TFunctionRef<void(ASTChild&)> Function)
{
	Function(SourceSkeletalMesh);
	Function(Matrix);
}


void UE::Mutable::Private::ASTOpSkeletalMeshTransformWithBone::Link(FProgram& Program, FLinkerOptions* Options)
{
	if (LinkedAddress)
	{
		return;
	}
	
	FOperation::FSkeletalMeshTransformWithBoneArgs Args;
	FMemory::Memzero(Args);
	if (SourceSkeletalMesh)
	{
		Args.SourceSkeletalMesh = SourceSkeletalMesh->LinkedAddress;
	}

	if (Matrix)
	{
		Args.Matrix = Matrix->LinkedAddress;
	}

	Args.BoneId = Program.AddConstant(BoneName);
	Args.ThresholdFactor = ThresholdFactor;
	Args.bTransformBonePose = bTransformBonePose;

	++Program.NumOps;
	LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());
		
	AppendCode(Program.ByteCode, GetOpType());
	AppendCode(Program.ByteCode, Args);
}


UE::Mutable::Private::FSourceDataDescriptor UE::Mutable::Private::ASTOpSkeletalMeshTransformWithBone::GetSourceDataDescriptor(FGetSourceDataDescriptorContext* Context) const
{
	if (SourceSkeletalMesh)
	{
		return SourceSkeletalMesh->GetSourceDataDescriptor(Context);
	}

	return {};
}
