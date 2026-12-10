// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpSkeletalMeshClipWithPrimitive.h"

#include "MuR/Model.h"

namespace UE::Mutable::Private
{

	ASTOpSkeletalMeshClipWithPrimitive::ASTOpSkeletalMeshClipWithPrimitive()
		: Source(this)
		, ClipPrimitive(this)
	{
	}


	ASTOpSkeletalMeshClipWithPrimitive::~ASTOpSkeletalMeshClipWithPrimitive()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}


	bool ASTOpSkeletalMeshClipWithPrimitive::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpSkeletalMeshClipWithPrimitive* Other = static_cast<const ASTOpSkeletalMeshClipWithPrimitive*>(&OtherUntyped);
			return Source == Other->Source &&
				ClipPrimitive == Other->ClipPrimitive &&
				FaceCullStrategy == Other->FaceCullStrategy;
		}
		return false;
	}


	uint32 ASTOpSkeletalMeshClipWithPrimitive::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(Source));
		Result = HashCombineFast(Result, GetTypeHash(ClipPrimitive));
		Result = HashCombineFast(Result, GetTypeHash(FaceCullStrategy));
		
		return Result;
	}


	Ptr<ASTOp> ASTOpSkeletalMeshClipWithPrimitive::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpSkeletalMeshClipWithPrimitive> New = new ASTOpSkeletalMeshClipWithPrimitive();

		New->Source = MapChild(Source.child());
		New->ClipPrimitive = MapChild(ClipPrimitive.child());
		New->FaceCullStrategy = FaceCullStrategy;

		return New;
	}


	void ASTOpSkeletalMeshClipWithPrimitive::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(Source);
		Func(ClipPrimitive);
	}


	void ASTOpSkeletalMeshClipWithPrimitive::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (!LinkedAddress)
		{
			FOperation::FSkeletalMeshClipWithPrimitiveExprArgs Args;
			FMemory::Memzero(Args);

			if (Source)
			{
				Args.Source = Source->LinkedAddress;
			}

			if (ClipPrimitive)
			{
				Args.Primitive = ClipPrimitive->LinkedAddress;
			}

			Args.FaceCullStrategy = FaceCullStrategy;

			++Program.NumOps;
			LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());
			
			AppendCode(Program.ByteCode, GetOpType());
			AppendCode(Program.ByteCode, Args);
		}

	}

	FSourceDataDescriptor ASTOpSkeletalMeshClipWithPrimitive::GetSourceDataDescriptor(FGetSourceDataDescriptorContext* Context) const
	{
		if (Source)
		{
			return Source->GetSourceDataDescriptor(Context);
		}

		return {};
	}
}
