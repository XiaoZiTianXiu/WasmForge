// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/ASTOpMeshAddMetadata.h"

#include "MuT/ASTOpMeshMorph.h"
#include "HAL/PlatformMath.h"
#include "MuR/Model.h"
#include "MuR/RefCounted.h"
#include "MuR/Types.h"


namespace UE::Mutable::Private
{

	ASTOpMeshAddMetadata::ASTOpMeshAddMetadata()
		: Source(this)
	{
	}


	ASTOpMeshAddMetadata::~ASTOpMeshAddMetadata()
	{
		// Explicit call needed to avoid recursive destruction
		ASTOp::RemoveChildren();
	}


	bool ASTOpMeshAddMetadata::IsEqual(const ASTOp& OtherUntyped) const
	{
		if (OtherUntyped.GetOpType() == GetOpType())
		{
			const ASTOpMeshAddMetadata* Other = static_cast<const ASTOpMeshAddMetadata*>(&OtherUntyped);
			return
				Source == Other->Source &&
				AssetUserDataIds == Other->AssetUserDataIds &&
				SkeletonId == Other->SkeletonId &&
				BonePosePriority == Other->BonePosePriority &&
				SocketPriority == Other->SocketPriority &&
				Sockets == Other->Sockets && 
				PhysicsAssetId == Other->PhysicsAssetId &&
				RealTimeMorphNames == Other->RealTimeMorphNames;
		}

		return false;
	}


	UE::Mutable::Private::Ptr<ASTOp> ASTOpMeshAddMetadata::Clone(MapChildFuncRef MapChild) const
	{
		Ptr<ASTOpMeshAddMetadata> NewOp = new ASTOpMeshAddMetadata();
		NewOp->Source = MapChild(Source.child());
		NewOp->SkeletonId = SkeletonId;
		NewOp->AssetUserDataIds = AssetUserDataIds;
		NewOp->BonePosePriority = BonePosePriority;
		NewOp->SocketPriority = SocketPriority;
		NewOp->Sockets = Sockets;
		NewOp->PhysicsAssetId = PhysicsAssetId;
		NewOp->RealTimeMorphNames = RealTimeMorphNames;
		return NewOp;
	}


	void ASTOpMeshAddMetadata::ForEachChild(const TFunctionRef<void(ASTChild&)> Func)
	{
		Func(Source);
	}


	uint32 ASTOpMeshAddMetadata::Hash() const
	{
		uint32 Result = GetTypeHash(GetOpType());

		Result = HashCombineFast(Result, GetTypeHash(Source));

		return Result;
	}


	void ASTOpMeshAddMetadata::Link(FProgram& Program, FLinkerOptions*)
	{
		// Already linked?
		if (!LinkedAddress)
		{	
			FOperation::MeshAddMetadataArgs Args;
			FMemory::Memzero(Args);
		
			Args.Source = Source ? Source->LinkedAddress : 0;
			
			using OpEnumFlags = FOperation::MeshAddMetadataArgs::EnumFlags;

			Args.Flags = OpEnumFlags::None;

			if (AssetUserDataIds.Num())
			{
				EnumAddFlags(Args.Flags, OpEnumFlags::HasAssetUserData);

				if (AssetUserDataIds.Num() > 1)
				{
					EnumAddFlags(Args.Flags, OpEnumFlags::IsAssetUserDataList);
					Args.AssetUserDataIds.ListAddress = Program.AddConstant(AssetUserDataIds);
				}
				else
				{
					Args.AssetUserDataIds.PassthroughId = AssetUserDataIds[0];
				}
			}

			if (RealTimeMorphNames.Num())
			{
				EnumAddFlags(Args.Flags, OpEnumFlags::HasRealTimeMorphNames);

				if (RealTimeMorphNames.Num() > 1)
				{
					EnumAddFlags(Args.Flags, OpEnumFlags::IsRealTimeMorphNamesList);
					Args.RealTimeMorphNames.ListAddress = Program.AddConstant(RealTimeMorphNames);
				}
				else
				{
					Args.RealTimeMorphNames.StringAddress = Program.AddConstant(RealTimeMorphNames[0]);
				}
			}

			Args.SkeletonId = SkeletonId;
			Args.BonePosePriority = BonePosePriority;
			Args.SocketPriority = SocketPriority;

			if (Sockets.Num())
			{
				EnumAddFlags(Args.Flags, OpEnumFlags::HasSockets);

				if (Sockets.Num() > 1)
				{
					EnumAddFlags(Args.Flags, OpEnumFlags::IsSocketsList);
					Args.Sockets.ListAddress = Program.AddConstant(Sockets);
				}
				else
				{
					Args.Sockets.SocketId = Program.AddConstant(Sockets[0]);
				}
			}

			Args.PhysicsAssetId = PhysicsAssetId;

			++Program.NumOps;
			LinkedAddress = MakeProgramAddress(GetOpType(), Program.ByteCode.Num());

			AppendCode(Program.ByteCode, GetOpType());
			AppendCode(Program.ByteCode, Args);
		}
	}


	FSourceDataDescriptor ASTOpMeshAddMetadata::GetSourceDataDescriptor(FGetSourceDataDescriptorContext* Context) const
	{
		if (Source)
		{
			return Source->GetSourceDataDescriptor(Context);
		}

		return {};
	}

}
