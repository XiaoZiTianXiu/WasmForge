// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpSkeletalMeshNew.h"

#include "CodeOptimiser.h"
#include "MuR/Model.h"


namespace UE::Mutable::Private
{
	ASTOpSkeletalMeshNew::ASTOpSkeletalMeshNew() : 
		OverlayMaterial(this) ,
		OverlayMaterialMaxDrawDistance(this),
		PostProcessAnimClass(this)
	{
	}
	

	ASTOpSkeletalMeshNew::~ASTOpSkeletalMeshNew()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}

	
	EOpType ASTOpSkeletalMeshNew::GetOpType() const
	{
		return EOpType::SK_NEW;
	}


	bool ASTOpSkeletalMeshNew::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpSkeletalMeshNew* Other = static_cast<const ASTOpSkeletalMeshNew*>(&OtherUntyped);
			return MaterialSlotMaterials == Other->MaterialSlotMaterials &&
				MaterialSlotNames == Other->MaterialSlotNames &&
				MaterialSlotIds == Other->MaterialSlotIds &&
				MaterialSlotUVChannelDensities == Other->MaterialSlotUVChannelDensities &&
				LODs == Other->LODs && 
				OverlayMaterial == Other->OverlayMaterial && 
				OverlayMaterialMaxDrawDistance == Other->OverlayMaterialMaxDrawDistance &&
				PostProcessAnimClass == Other->PostProcessAnimClass;
		}
		return false;
	}


	uint32 ASTOpSkeletalMeshNew::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());
		
		Result = HashCombineFast(Result, GetTypeHash(MaterialSlotMaterials));
		Result = HashCombineFast(Result, GetTypeHash(MaterialSlotNames));
		Result = HashCombineFast(Result, GetTypeHash(MaterialSlotIds));
		Result = HashCombineFast(Result, GetTypeHash(MaterialSlotUVChannelDensities));
		Result = HashCombineFast(Result, GetTypeHash(LODs));
		Result = HashCombineFast(Result, GetTypeHash(OverlayMaterial));
		Result = HashCombineFast(Result, GetTypeHash(OverlayMaterialMaxDrawDistance));
		Result = HashCombineFast(Result, GetTypeHash(PostProcessAnimClass));
		
		return Result;
	}


	Ptr<ASTOp> ASTOpSkeletalMeshNew::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpSkeletalMeshNew> New = new ASTOpSkeletalMeshNew();
		
		for (const ASTChild& MaterialSlot : MaterialSlotMaterials)
		{
			New->MaterialSlotMaterials.Emplace(New, MapChild(MaterialSlot.child()));
		}
		
		New->MaterialSlotNames = MaterialSlotNames;
		New->MaterialSlotIds = MaterialSlotIds;
		New->MaterialSlotUVChannelDensities = MaterialSlotUVChannelDensities;

		for (const ASTChild& LOD : LODs)
		{
			New->LODs.Emplace(New, MapChild(LOD.child()));
		}
		
		New->OverlayMaterial = MapChild(OverlayMaterial.child());
		New->OverlayMaterialMaxDrawDistance = MapChild(OverlayMaterialMaxDrawDistance.child());
		New->PostProcessAnimClass = MapChild(PostProcessAnimClass.child());
		
		return New;
	}


	void ASTOpSkeletalMeshNew::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		for (ASTChild& Material : MaterialSlotMaterials)
		{
			Func(Material);
		}
		
		for (ASTChild& LOD : LODs)
		{
			Func(LOD);
		}
		
		Func(OverlayMaterial);
		Func(OverlayMaterialMaxDrawDistance);
		Func(PostProcessAnimClass);
	}


	void ASTOpSkeletalMeshNew::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (LinkedAddress)
		{
			return;
		}

		FOperation::FSkeletalMeshNewArgs Args;
		FMemory::Memzero(Args);
		
		TArray<FOperation::ADDRESS> LinkedMaterialAddresses;
		LinkedMaterialAddresses.Reserve(MaterialSlotMaterials.Num());

		TArray<FName> LinkedMaterialSlotNames;
		LinkedMaterialSlotNames.Reserve(MaterialSlotMaterials.Num());

		TArray<uint32> LinkedMaterialSlotIds;
		LinkedMaterialSlotIds.Reserve(MaterialSlotMaterials.Num());

		TArray<FMutableMeshUVChannelInfo> LinkedMaterialSlotUVChannelDensities;
		LinkedMaterialSlotUVChannelDensities.Reserve(MaterialSlotMaterials.Num());

		auto CacheChildRelevantParameters = [&Program](const ASTChild& TargetOp) -> void
		{
			SubtreeRelevantParametersVisitorAST Visitor;
			Visitor.Run(TargetOp.child());
			
			TArray<uint16> Params;
			for (const FString& ParameterName : Visitor.Parameters)
			{
				for (int32 ParameterIndex = 0; ParameterIndex < Program.Parameters.Num(); ++ParameterIndex)
				{
					const FParameterDesc& ParameterDescription = Program.Parameters[ParameterIndex];
					if (ParameterDescription.Name == ParameterName)
					{
						Params.Add(uint16(ParameterIndex));
						break;
					}
				}
			}

			Params.Sort();

			int32 It = Program.ParameterLists.Find(Params);

			if (It != INDEX_NONE)
			{
				Program.RelevantParameterList.Add(TargetOp->LinkedAddress, It);
			}
			else
			{
				Program.RelevantParameterList.Add(TargetOp->LinkedAddress, Program.ParameterLists.Num());
				Program.ParameterLists.Add(Params);
			}
		};
		
		for (int32 MaterialSlotIndex = 0; MaterialSlotIndex < MaterialSlotMaterials.Num(); ++MaterialSlotIndex)
		{
			const ASTChild& Material = MaterialSlotMaterials[MaterialSlotIndex];
			if (!Material)
			{
				continue;
			}

			LinkedMaterialAddresses.Add(Material->LinkedAddress);
			LinkedMaterialSlotNames.Add(MaterialSlotNames[MaterialSlotIndex]);
			LinkedMaterialSlotIds.Add(MaterialSlotIds[MaterialSlotIndex]);
			LinkedMaterialSlotUVChannelDensities.Add(MaterialSlotUVChannelDensities[MaterialSlotIndex]);

			// Find out relevant parameters. \todo: this may be optimised by reusing partial
			// values in a LINK_CONTEXT or similar
			CacheChildRelevantParameters(Material);
		} 
		
		Args.MaterialSlotMaterials = Program.AddConstant(LinkedMaterialAddresses);
		Args.MaterialSlotNames = Program.AddConstant(LinkedMaterialSlotNames);
		Args.MaterialSlotIds = Program.AddConstant(LinkedMaterialSlotIds);
		Args.MaterialSlotUVChannelDensities = Program.AddConstant(LinkedMaterialSlotUVChannelDensities);

		TArray<FOperation::ADDRESS> LODAddresses;
		LODAddresses.SetNum(LODs.Num());
		for (int32 LODIndex = 0; LODIndex < LODs.Num(); ++LODIndex)
		{
			const ASTChild& LOD = LODs[LODIndex];
			if (LOD)
			{
				LODAddresses[LODIndex] = LOD->LinkedAddress;
			}
		}
		
		Args.LODs = Program.AddConstant(LODAddresses);
		
		if (OverlayMaterial)
		{
			check(OverlayMaterial->LinkedAddress);
			Args.OverlayMaterial = OverlayMaterial->LinkedAddress;
			
			// todo Lambda/func
			CacheChildRelevantParameters(OverlayMaterial);
		}
		
		if (OverlayMaterialMaxDrawDistance)
		{
			check(OverlayMaterialMaxDrawDistance->LinkedAddress);
			Args.OverlayMaterialMaxDrawDistance = OverlayMaterialMaxDrawDistance->LinkedAddress;
		}
		
		if (PostProcessAnimClass)
		{
			check(PostProcessAnimClass->LinkedAddress);
			Args.PostProcessAnimClass = PostProcessAnimClass->LinkedAddress;
		}

		++Program.NumOps;
		LinkedAddress = MakeProgramAddress(GetOpType(), (FOperation::ADDRESS)Program.ByteCode.Num());
		
		AppendCode(Program.ByteCode, GetOpType()); 
		AppendCode(Program.ByteCode, Args);
	}
}
