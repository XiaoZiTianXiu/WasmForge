// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpSkeletalMeshObjectConvert.h"

#include "CodeOptimiser.h"
#include "MuR/Model.h"


namespace UE::Mutable::Private
{
	ASTOpSkeletalMeshObjectConvert::ASTOpSkeletalMeshObjectConvert() :
		SkeletalMesh(this)
	{
	}
	

	ASTOpSkeletalMeshObjectConvert::~ASTOpSkeletalMeshObjectConvert()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}

	
	EOpType ASTOpSkeletalMeshObjectConvert::GetOpType() const
	{
		return EOpType::SKO_CONVERT;
	}


	bool ASTOpSkeletalMeshObjectConvert::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpSkeletalMeshObjectConvert* Other = static_cast<const ASTOpSkeletalMeshObjectConvert*>(&OtherUntyped);
			return SkeletalMesh == Other->SkeletalMesh &&
				PhysicsAssetId == Other->PhysicsAssetId &&
				ShadowPhysicsAssetId == Other->ShadowPhysicsAssetId &&
				bEnablePerPolyCollision == Other->bEnablePerPolyCollision &&
				Name == Other->Name &&
				NumLODs == Other->NumLODs &&
				FirstLODAvailable == Other->FirstLODAvailable &&
				FirstLODResident == Other->FirstLODResident &&
				MinLODs == Other->MinLODs &&
				MinQualityLevelLODs == Other->MinQualityLevelLODs &&
				LODSettingsId == Other->LODSettingsId &&
				SkeletonId == Other->SkeletonId &&
				bSupportUniformlyDistributedSampling == Other->bSupportUniformlyDistributedSampling &&
				bAllowCPUAccess == Other->bAllowCPUAccess;
		}
		return false;
	}


	uint32 ASTOpSkeletalMeshObjectConvert::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());
		
		Result = HashCombineFast(Result, GetTypeHash(SkeletalMesh));
		Result = HashCombineFast(Result, GetTypeHash(PhysicsAssetId));
		Result = HashCombineFast(Result, GetTypeHash(ShadowPhysicsAssetId));
		Result = HashCombineFast(Result, GetTypeHash(bEnablePerPolyCollision));
		Result = HashCombineFast(Result, GetTypeHash(Name));
		Result = HashCombineFast(Result, GetTypeHash(NumLODs));
		Result = HashCombineFast(Result, GetTypeHash(FirstLODAvailable));
		Result = HashCombineFast(Result, GetTypeHash(FirstLODResident));
		Result = HashCombineFast(Result, GetTypeHash(MinLODs));
		Result = HashCombineFast(Result, GetTypeHash(MinQualityLevelLODs));
		Result = HashCombineFast(Result, GetTypeHash(LODSettingsId));
		Result = HashCombineFast(Result, GetTypeHash(SkeletonId));
		Result = HashCombineFast(Result, GetTypeHash(bSupportUniformlyDistributedSampling));
		Result = HashCombineFast(Result, GetTypeHash(bAllowCPUAccess));
		
		return Result;
	}


	Ptr<ASTOp> ASTOpSkeletalMeshObjectConvert::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpSkeletalMeshObjectConvert> New = new ASTOpSkeletalMeshObjectConvert();
		
		New->SkeletalMesh = MapChild(SkeletalMesh.child());
		New->PhysicsAssetId = PhysicsAssetId;
		New->ShadowPhysicsAssetId = ShadowPhysicsAssetId;
		New->bEnablePerPolyCollision = bEnablePerPolyCollision;
		New->Name = Name;
		New->NumLODs = NumLODs;
		New->FirstLODAvailable = FirstLODAvailable;
		New->FirstLODResident = FirstLODResident;
		New->MinLODs = MinLODs;
		New->MinQualityLevelLODs = MinQualityLevelLODs;
		New->LODSettingsId = LODSettingsId;
		New->SkeletonId = SkeletonId;
		New->bSupportUniformlyDistributedSampling = bSupportUniformlyDistributedSampling;
		New->bAllowCPUAccess = bAllowCPUAccess;
		
		return New;
	}


	void ASTOpSkeletalMeshObjectConvert::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(SkeletalMesh);
	}


	void ASTOpSkeletalMeshObjectConvert::Link(FProgram& Program, FLinkerOptions*)
	{
		if (LinkedAddress)
		{
			return;
		}

		FOperation::FSkeletalMeshObjectConvertArgs Args;
		FMemory::Memzero(Args);
		
		if (SkeletalMesh)
		{
			Args.SkeletalMesh = SkeletalMesh->LinkedAddress;
		}

		Args.PhysicsAssetId = PhysicsAssetId;
		Args.ShadowPhysicsAssetId = ShadowPhysicsAssetId;
		Args.LODSettingsId = LODSettingsId;
		Args.SkeletonId = SkeletonId;
		Args.bEnablePerPolyCollision = bEnablePerPolyCollision;
		Args.Name = Program.AddConstant(Name);
		Args.NumLODs = NumLODs;
		Args.FirstLODAvailable = FirstLODAvailable;
		Args.FirstLODResident = FirstLODResident;
		
		{
			TArray<FName> Keys;
			Keys.Reserve(MinLODs.PerPlatform.Num());

			TArray<int32> Values;
			Values.Reserve(MinLODs.PerPlatform.Num());

			for (const TTuple<FName, int32>& Pair : MinLODs.PerPlatform)
			{
				Keys.Add(Pair.Key);
				Values.Add(Pair.Value);
			}
		
			Args.MinLODsDefault = MinLODs.Default;
			Args.MinLODsKeys = Program.AddConstant(Keys);
			Args.MinLODsValues = Program.AddConstant(Values);
		}
		
		{
			TArray<int32> Keys;
			Keys.Reserve(MinQualityLevelLODs.PerQuality.Num());

			TArray<int32> Values;
			Values.Reserve(MinQualityLevelLODs.PerQuality.Num());

			for (const TTuple<int32, int32>& Pair : MinQualityLevelLODs.PerQuality)
			{
				Keys.Add(Pair.Key);
				Values.Add(Pair.Value);
			}
		
			Args.MinQualityLevelLODsDefault = MinQualityLevelLODs.Default;
			Args.MinQualityLevelLODsKeys = Program.AddConstant(Keys);
			Args.MinQualityLevelLODsValues = Program.AddConstant(Values);
		}
		
		Args.bAllowCPUAccess = Program.AddConstant(bAllowCPUAccess);
		Args.bSupportUniformlyDistributedSampling = Program.AddConstant(bSupportUniformlyDistributedSampling);

		++Program.NumOps;
		LinkedAddress = MakeProgramAddress(GetOpType(), (FOperation::ADDRESS)Program.ByteCode.Num());
		
		AppendCode(Program.ByteCode, GetOpType()); 
		AppendCode(Program.ByteCode, Args);
	}
}
