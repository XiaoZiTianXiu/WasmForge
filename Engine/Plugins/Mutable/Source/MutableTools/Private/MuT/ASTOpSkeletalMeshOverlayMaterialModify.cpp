// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpSkeletalMeshOverlayMaterialModify.h"

#include "HAL/PlatformMath.h"
#include "Misc/AssertionMacros.h"
#include "MuR/Model.h"
#include "MuR/Parameters.h"
#include "MuR/RefCounted.h"
#include "MuR/Types.h"
#include "MuT/CodeOptimiser.h"


namespace UE::Mutable::Private
{
	ASTOpSkeletalMeshOverlayMaterialModify::ASTOpSkeletalMeshOverlayMaterialModify()
		: SkeletalMesh(this)
		, NewMaterial(this)
	{
	}


	ASTOpSkeletalMeshOverlayMaterialModify::~ASTOpSkeletalMeshOverlayMaterialModify()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}


	void ASTOpSkeletalMeshOverlayMaterialModify::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(SkeletalMesh);
		Func(NewMaterial);
	}


	bool ASTOpSkeletalMeshOverlayMaterialModify::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpSkeletalMeshOverlayMaterialModify* Other = static_cast<const ASTOpSkeletalMeshOverlayMaterialModify*>(&OtherUntyped);

			return MaterialSlotNameToModify == Other->MaterialSlotNameToModify &&
				MaterialSlotIndexToModify == Other->MaterialSlotIndexToModify &&
				bMeshOverlayMaterial == Other->bMeshOverlayMaterial &&
				SkeletalMesh == Other->SkeletalMesh &&
				NewMaterial == Other->NewMaterial;
		}

		return false;
	}


	Ptr<ASTOp> ASTOpSkeletalMeshOverlayMaterialModify::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpSkeletalMeshOverlayMaterialModify> Result = new ASTOpSkeletalMeshOverlayMaterialModify();

		Result->MaterialSlotNameToModify = MaterialSlotNameToModify;
		Result->MaterialSlotIndexToModify = MaterialSlotIndexToModify;
		Result->bMeshOverlayMaterial = bMeshOverlayMaterial;
		Result->SkeletalMesh = MapChild(SkeletalMesh.child());
		Result->NewMaterial = MapChild(NewMaterial.child());

		return Result;
	}


	EOpType ASTOpSkeletalMeshOverlayMaterialModify::GetOpType() const
	{
		return EOpType::SK_OVERLAYMATERIALMODIFY;
	}


	uint32 ASTOpSkeletalMeshOverlayMaterialModify::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(MaterialSlotNameToModify));
		Result = HashCombineFast(Result, GetTypeHash(MaterialSlotIndexToModify));
		Result = HashCombineFast(Result, GetTypeHash(bMeshOverlayMaterial));
		Result = HashCombineFast(Result, GetTypeHash(SkeletalMesh));
		Result = HashCombineFast(Result, GetTypeHash(NewMaterial));

		return Result;
	}


	void ASTOpSkeletalMeshOverlayMaterialModify::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (!LinkedAddress)
		{
			FOperation::FSkeletalMeshOverlayMaterialModifyArgs Args;
			FMemory::Memzero(Args);

			Args.MaterialSlotName = Program.AddConstant(MaterialSlotNameToModify);

			// Explicit assignment after Memzero: index 0 is valid, only INDEX_NONE (-1) selects name mode.
			Args.MaterialSlotIndex = MaterialSlotIndexToModify;
			Args.bMeshOverlayMaterial = bMeshOverlayMaterial ? 1 : 0;

			if (SkeletalMesh)
			{
				Args.SkeletalMesh = SkeletalMesh->LinkedAddress;
			}

			// No material, address 0, leaves the target without an overlay material.
			if (NewMaterial)
			{
				Args.NewMaterial = NewMaterial->LinkedAddress;

				// Record the parameters the material depends on, as the material slot modification does.
				SubtreeRelevantParametersVisitorAST Visitor;
				Visitor.Run(NewMaterial.child());

				TArray<uint16> Parameters;
				for (const FString& ParameterName : Visitor.Parameters)
				{
					for (int32 ParameterIndex = 0; ParameterIndex < Program.Parameters.Num(); ++ParameterIndex)
					{
						if (Program.Parameters[ParameterIndex].Name == ParameterName)
						{
							Parameters.Add(uint16(ParameterIndex));
							break;
						}
					}
				}

				Parameters.Sort();

				const int32 ParameterListIndex = Program.ParameterLists.Find(Parameters);
				if (ParameterListIndex != INDEX_NONE)
				{
					Program.RelevantParameterList.Add(NewMaterial->LinkedAddress, ParameterListIndex);
				}
				else
				{
					Program.RelevantParameterList.Add(NewMaterial->LinkedAddress, Program.ParameterLists.Num());
					Program.ParameterLists.Add(Parameters);
				}
			}

			++Program.NumOps;
			LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

			AppendCode(Program.ByteCode, GetOpType());
			AppendCode(Program.ByteCode, Args);
		}
	}


	FSourceDataDescriptor ASTOpSkeletalMeshOverlayMaterialModify::GetSourceDataDescriptor(FGetSourceDataDescriptorContext* Context) const
	{
		if (SkeletalMesh)
		{
			return SkeletalMesh->GetSourceDataDescriptor(Context);
		}

		return {};
	}
}
