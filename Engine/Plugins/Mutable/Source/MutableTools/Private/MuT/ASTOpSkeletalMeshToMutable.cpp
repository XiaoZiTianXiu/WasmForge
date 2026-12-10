// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpSkeletalMeshToMutable.h"

#include "MuT/ASTOpBoolEqualIntConst.h"
#include "MuR/Model.h"


namespace UE::Mutable::Private
{
	ASTOpSkeletalMeshToMutable::ASTOpSkeletalMeshToMutable() :
		SkeletalMeshObject(this)
	{
	}

	ASTOpSkeletalMeshToMutable::~ASTOpSkeletalMeshToMutable()
	{
		// Explicit call needed to avoid recursive destruction
		RemoveChildren();
	}


	void ASTOpSkeletalMeshToMutable::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(SkeletalMeshObject);
	}


	bool ASTOpSkeletalMeshToMutable::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpSkeletalMeshToMutable* Other = static_cast<const ASTOpSkeletalMeshToMutable*>(&OtherUntyped);

			return
				ConversionFlags == Other->ConversionFlags &&
				bAsPassthrough == Other->bAsPassthrough &&
				MeshID == Other->MeshID &&
				SkeletalMeshObject == Other->SkeletalMeshObject;
		}
		
		return false;
	}


	Ptr<ASTOp> ASTOpSkeletalMeshToMutable::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpSkeletalMeshToMutable> New = new ASTOpSkeletalMeshToMutable();

		New->ConversionFlags = ConversionFlags;
		New->bAsPassthrough = bAsPassthrough;
		New->MeshID = MeshID;
		New->SkeletalMeshObject = ASTChild(New, MapChild(SkeletalMeshObject.child()));

		return New;
	}

	uint32 ASTOpSkeletalMeshToMutable::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(ConversionFlags));
		Result = HashCombineFast(Result, GetTypeHash(bAsPassthrough));
		Result = HashCombineFast(Result, GetTypeHash(MeshID));
		Result = HashCombineFast(Result, GetTypeHash(SkeletalMeshObject));

		return Result;
	}


	void ASTOpSkeletalMeshToMutable::Assert()
	{
		ASTOp::Assert();
	}

	void ASTOpSkeletalMeshToMutable::Link(FProgram& Program, FLinkerOptions*)
	{
		if (!LinkedAddress)
		{
			FOperation::FSkeletalMeshConvertArgs Args;
			FMemory::Memzero(Args);

			if (SkeletalMeshObject)
			{
				check(SkeletalMeshObject->LinkedAddress);
				Args.SkeletalMeshObject = SkeletalMeshObject->LinkedAddress;
			}

			Args.ConversionFlags = ConversionFlags;
			Args.bAsPassthrough = bAsPassthrough;
			Args.MeshID = MeshID;

			++Program.NumOps;
			LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

			AppendCode(Program.ByteCode, GetOpType());
			AppendCode(Program.ByteCode, Args);
		}
	}
}
