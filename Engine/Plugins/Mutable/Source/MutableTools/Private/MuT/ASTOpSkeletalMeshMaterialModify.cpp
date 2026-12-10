// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpSkeletalMeshMaterialModify.h"

#include "MuT/ASTOpBoolEqualIntConst.h"
#include "HAL/PlatformMath.h"
#include "Materials/MaterialExpressionLandscapeVisibilityMask.h"
#include "Misc/AssertionMacros.h"
#include "MuR/Model.h"
#include "MuR/Parameters.h"
#include "MuR/RefCounted.h"
#include "MuR/Types.h"
#include "MuT/CodeOptimiser.h"


namespace UE::Mutable::Private
{
	ASTOpSkeletalMeshMaterialModify::ASTOpSkeletalMeshMaterialModify()
		: SkeletalMesh(this)
		, NewMaterial(this)
	{
	}

	ASTOpSkeletalMeshMaterialModify::~ASTOpSkeletalMeshMaterialModify()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}


	void ASTOpSkeletalMeshMaterialModify::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(SkeletalMesh);
		Func(NewMaterial);
	}


	bool ASTOpSkeletalMeshMaterialModify::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpSkeletalMeshMaterialModify* Other = static_cast<const ASTOpSkeletalMeshMaterialModify*>(&OtherUntyped);

			return GetOpType() == Other->GetOpType() &&
				MaterialSlotNameToModify == Other->MaterialSlotNameToModify &&
				MaterialSlotIndexToModify == Other->MaterialSlotIndexToModify &&
				SkeletalMesh == Other->SkeletalMesh &&
				NewMaterial == Other->NewMaterial;
		}

		return false;
	}


	UE::Mutable::Private::Ptr<ASTOp> ASTOpSkeletalMeshMaterialModify::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpSkeletalMeshMaterialModify> Result = new ASTOpSkeletalMeshMaterialModify();

		Result->MaterialSlotNameToModify = MaterialSlotNameToModify;
		Result->MaterialSlotIndexToModify = MaterialSlotIndexToModify;
		Result->SkeletalMesh = MapChild(SkeletalMesh.child());
		Result->NewMaterial = MapChild(NewMaterial.child());

		return Result;
	}


	EOpType ASTOpSkeletalMeshMaterialModify::GetOpType() const
	{ 
		return EOpType::SK_MATERIALMODIFY;
	}

	uint32 ASTOpSkeletalMeshMaterialModify::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(MaterialSlotNameToModify));
		Result = HashCombineFast(Result, GetTypeHash(MaterialSlotIndexToModify));
		Result = HashCombineFast(Result, GetTypeHash(SkeletalMesh));
		Result = HashCombineFast(Result, GetTypeHash(NewMaterial));
		
		return Result;
	}


	void ASTOpSkeletalMeshMaterialModify::Assert()
	{
		ASTOp::Assert();
	}


	void ASTOpSkeletalMeshMaterialModify::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (!LinkedAddress)
		{
			FOperation::FSkeletalMeshMaterialModifyArgs Args;
			FMemory::Memzero(Args);

			Args.MaterialSlotName = Program.AddConstant(MaterialSlotNameToModify);

			// Explicit assignment after Memzero: index 0 is valid, only INDEX_NONE (-1) selects name mode.
			Args.MaterialSlotIndex = MaterialSlotIndexToModify;

			if (SkeletalMesh)
			{
				Args.SkeletalMesh = SkeletalMesh->LinkedAddress;
			}

			if (NewMaterial)
			{
				Args.NewMaterial = NewMaterial->LinkedAddress;

				// Code from the removed operation IN_ADDIMAGE:
				// Find out relevant parameters. \todo: this may be optimised by reusing partial
				// values in a LINK_CONTEXT or similar
				SubtreeRelevantParametersVisitorAST visitor;
				visitor.Run(NewMaterial.child());

				TArray<uint16> params;
				for (const FString& paramName : visitor.Parameters)
				{
					for (int32 i = 0; i < Program.Parameters.Num(); ++i)
					{
						const auto& param = Program.Parameters[i];
						if (param.Name == paramName)
						{
							params.Add(uint16(i));
							break;
						}
					}
				}

				params.Sort();

				auto it = Program.ParameterLists.Find(params);

				if (it != INDEX_NONE)
				{
					Program.RelevantParameterList.Add(NewMaterial->LinkedAddress, it);
				}
				else
				{
					Program.RelevantParameterList.Add(NewMaterial->LinkedAddress, Program.ParameterLists.Num());
					Program.ParameterLists.Add(params);
				}
			}

			++Program.NumOps;
			LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());
			
			AppendCode(Program.ByteCode, GetOpType());
			AppendCode(Program.ByteCode, Args);
		}
	}

	FSourceDataDescriptor ASTOpSkeletalMeshMaterialModify::GetSourceDataDescriptor(FGetSourceDataDescriptorContext* Context) const
	{
		if (SkeletalMesh)
		{
			return SkeletalMesh->GetSourceDataDescriptor(Context);
		}

		return {};
	}
}

