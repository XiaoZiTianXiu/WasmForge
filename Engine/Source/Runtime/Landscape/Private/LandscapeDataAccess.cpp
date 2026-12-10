// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LandscapeDataAccess.h"
#include "LandscapeComponent.h"
#include "LandscapePrivate.h"
#include "LandscapeProxy.h"

#if WITH_EDITOR

namespace UE::Landscape::Private
{
	static bool IsTextureSourceReadable(UTexture2D* InTexture)
	{
		// A missing or undecodable payload fails for every mip, so mip 0 stands for the chain. A payload truncated after mip 0 isn't handled.
		if (InTexture->Source.LockMipReadOnly(0) == nullptr)
		{
			return false;
		}
		InTexture->Source.UnlockMip(0);
		return true;
	}

	static TArray64<uint8> MakeDefaultData(const UTexture2D* InTexture, int64 InNumBytes)
	{
		TArray64<uint8> Data;
		Data.AddZeroed(InNumBytes);
		if ((InTexture->LODGroup == TEXTUREGROUP_Terrain_Heightmap) && (InTexture->Source.GetFormat() == TSF_BGRA8))
		{
			TArrayView64<FColor> Texels(reinterpret_cast<FColor*>(Data.GetData()), Data.Num() / sizeof(FColor));
			for (FColor& Texel : Texels)
			{
				Texel = LandscapeDataAccess::GetDefaultPackedHeightColor();
			}
		}
		return Data;
	}

	static TArray64<uint8> MakeDefaultMipChain(const UTexture2D* InTexture)
	{
		int64 NumBytes = 0;
		for (int32 MipIndex = 0; MipIndex < InTexture->Source.GetNumMips(); ++MipIndex)
		{
			NumBytes += InTexture->Source.CalcMipSize(MipIndex);
		}
		return MakeDefaultData(InTexture, NumBytes);
	}

	bool ResetTextureSourceIfUnreadable(UTexture2D* InTexture, EUnreadableTextureSourceReset InResetMode)
	{
		// Replacing a source and waiting for its build is game thread only (see FTextureSource::LockMipInternal), and so is the proxy's reaction to it
		check(IsInGameThread());

		FTextureSource& Source = InTexture->Source;
		if ((Source.GetSizeX() <= 0) || (Source.GetSizeY() <= 0) || (Source.GetNumMips() <= 0) || (Source.GetFormat() == TSF_Invalid))
		{
			UE_LOGF(LogLandscape, Error, "Landscape texture '%ls' has no source data, and no dimensions to reset it with.", *InTexture->GetPathName());
			return false;
		}

		// No texture build may read the source while it is probed and replaced
		InTexture->BlockOnAnyAsyncBuild();
		if (IsTextureSourceReadable(InTexture))
		{
			return false;
		}

		const TArray64<uint8> DefaultData = MakeDefaultMipChain(InTexture);
		Source.Init(Source.GetSizeX(), Source.GetSizeY(), Source.GetNumSlices(), Source.GetNumMips(), Source.GetFormat(), DefaultData.GetData());

		const bool bHasRebuiltResource = (InResetMode == EUnreadableTextureSourceReset::RebuildResource);
		if (bHasRebuiltResource)
		{
			// The old resource was built from the DDC, or never built. The wait keeps a caller that reads or writes the source next from doing so
			// while the build reads it.
			InTexture->UpdateResource();
			InTexture->BlockOnAnyAsyncBuild();
		}

		// The owning proxy forgets what its readback wrote to the texture, updates the components using it and reports the reset
		if (ALandscapeProxy* Proxy = InTexture->GetTypedOuter<ALandscapeProxy>())
		{
			Proxy->OnTextureSourceReset(InTexture, bHasRebuiltResource);
		}
		else
		{
			UE_LOGF(LogLandscape, Warning, "Landscape texture '%ls' has source data that cannot be decoded (corrupt or missing payload). It was reset to default data.", *InTexture->GetPathName());
		}
		return true;
	}

	void ReadTextureSourceMip(UTexture2D* InTexture, int32 InMipIndex, TArray64<uint8>& OutMipData, EUnreadableTextureSourceReset InResetMode)
	{
		// Game thread or parallel game thread only. Any other thread has no guarantee that game thread code isn't replacing or unloading the
		// source it reads (see FLandscapeComponentDataInterfaceBase).
		check(IsInGameThread() || IsInParallelGameThread());

		if (InTexture->Source.GetMipData(OutMipData, InMipIndex))
		{
			return;
		}

		if (IsInGameThread())
		{
			// Known race, accepted: the thread that calls a ParallelFor runs iterations too, so a game thread iteration can reset the source here
			// (FTextureSource::Init isn't synchronized) while a worker iteration still reads it, e.g. the PCG landscape cache build. It takes an
			// unreadable payload on a texture shared by both iterations, which crashed every reader before this reset existed. Closing it means
			// a lock on the source or a reset pass on the game thread before the ParallelFor.
			ResetTextureSourceIfUnreadable(InTexture, InResetMode);
			verifyf(InTexture->Source.GetMipData(OutMipData, InMipIndex), TEXT("Failed to read mip %d of landscape texture '%s'"), InMipIndex, *InTexture->GetPathName());
		}
		else
		{
			// Only the game thread can reset the source, since it has to wait for the texture build. A parallel game thread worker (e.g. the PCG
			// landscape cache's ParallelFor) gets default data and leaves the source to the next game thread reader
			OutMipData = MakeDefaultData(InTexture, InTexture->Source.CalcMipSize(InMipIndex));
		}
	}

	FTextureSource::FMipData ReadTextureSourceMips(UTexture2D* InTexture)
	{
		// FMipData can't be reassigned, hence the two reads
		{
			FTextureSource::FMipData MipData = InTexture->Source.GetMipData(nullptr);
			if (MipData.IsValid())
			{
				return MipData;
			}
		}
		ResetTextureSourceIfUnreadable(InTexture);
		FTextureSource::FMipData MipData = InTexture->Source.GetMipData(nullptr);
		checkf(MipData.IsValid(), TEXT("Failed to read the mips of landscape texture '%s'"), *InTexture->GetPathName());
		return MipData;
	}

	uint8* LockTextureSourceMip(UTexture2D* InTexture, int32 InMipIndex)
	{
		uint8* MipData = InTexture->Source.LockMip(InMipIndex);
		if (MipData == nullptr)
		{
			ResetTextureSourceIfUnreadable(InTexture);
			MipData = InTexture->Source.LockMip(InMipIndex);
		}
		checkf(MipData != nullptr, TEXT("Failed to lock mip %d of landscape texture '%s'"), InMipIndex, *InTexture->GetPathName());
		return MipData;
	}

	const uint8* LockTextureSourceMipReadOnly(UTexture2D* InTexture, int32 InMipIndex, EUnreadableTextureSourceReset InResetMode, bool* bOutWasReset)
	{
		bool bWasReset = false;
		const uint8* MipData = InTexture->Source.LockMipReadOnly(InMipIndex);
		if (MipData == nullptr)
		{
			bWasReset = ResetTextureSourceIfUnreadable(InTexture, InResetMode);
			MipData = InTexture->Source.LockMipReadOnly(InMipIndex);
		}
		checkf(MipData != nullptr, TEXT("Failed to lock mip %d of landscape texture '%s'"), InMipIndex, *InTexture->GetPathName());
		if (bOutWasReset != nullptr)
		{
			*bOutWasReset = bWasReset;
		}
		return MipData;
	}
}

void* FLandscapeDataInterface::LockMipOrResetSource(UTexture2D* Texture, int32 MipLevel)
{
	check(MipLevel < Texture->Source.GetNumMips());

	TArray<FLockedMipDataInfo>* MipInfo = LockedMipInfoMap.Find(Texture);
	if (MipInfo == nullptr)
	{
		MipInfo = &LockedMipInfoMap.Add(Texture);
		MipInfo->AddDefaulted(Texture->Source.GetNumMips());
	}

	FLockedMipDataInfo& LockedMipInfo = (*MipInfo)[MipLevel];
	if (LockedMipInfo.MipData.Num() == 0)
	{
		UE::Landscape::Private::ReadTextureSourceMip(Texture, MipLevel, LockedMipInfo.MipData);
	}
	LockedMipInfo.LockCount++;

	return LockedMipInfo.MipData.GetData();
}

FLandscapeComponentDataInterfaceBase::FLandscapeComponentDataInterfaceBase(ULandscapeComponent* InComponent, int32 InMipLevel, bool bInWorkOnEditingLayer)
	: MipLevel(InMipLevel)
{
	check(IsInParallelGameThread() || IsInGameThread());

	UTexture2D* HeightMapTexture = InComponent->GetHeightmap(bInWorkOnEditingLayer);
	HeightmapStride = HeightMapTexture->Source.GetSizeX() >> InMipLevel;
	HeightmapComponentOffsetX = FMath::RoundToInt((HeightMapTexture->Source.GetSizeX() >> InMipLevel) * InComponent->HeightmapScaleBias.Z);
	HeightmapComponentOffsetY = FMath::RoundToInt((HeightMapTexture->Source.GetSizeY() >> InMipLevel) * InComponent->HeightmapScaleBias.W);
	HeightmapSubsectionOffset = (InComponent->SubsectionSizeQuads + 1) >> InMipLevel;

	ComponentSizeQuads = InComponent->ComponentSizeQuads;
	ComponentSizeVerts = (InComponent->ComponentSizeQuads + 1) >> InMipLevel;
	SubsectionSizeVerts = (InComponent->SubsectionSizeQuads + 1) >> InMipLevel;
	ComponentNumSubsections = InComponent->NumSubsections;
}

FLandscapeComponentDataInterface::FLandscapeComponentDataInterface(ULandscapeComponent* InComponent, int32 InMipLevel, bool bInWorkOnEditingLayer)
	: FLandscapeComponentDataInterfaceBase(InComponent, InMipLevel, bInWorkOnEditingLayer)
	, Component(InComponent)
	, bWorkOnEditingLayer(bInWorkOnEditingLayer)
	, HeightMipData(nullptr)
{
	check(IsInParallelGameThread() || IsInGameThread());

	UTexture2D* HeightMapTexture = InComponent->GetHeightmap(bWorkOnEditingLayer);
	if (MipLevel < HeightMapTexture->Source.GetNumMips())
	{
		HeightMipData = (FColor*)DataInterface.LockMipOrResetSource(HeightMapTexture, MipLevel);
	}
}

FLandscapeComponentDataInterface::~FLandscapeComponentDataInterface()
{
	check(IsInParallelGameThread() || IsInGameThread());

	if (HeightMipData)
	{
		UTexture2D* HeightMapTexture = Component->GetHeightmap(bWorkOnEditingLayer);
		DataInterface.UnlockMip(HeightMapTexture, MipLevel);
	}
}

void FLandscapeComponentDataInterface::GetHeightmapTextureData(TArray<FColor>& OutData, bool bOkToFail)
{
	check(IsInParallelGameThread() || IsInGameThread());
	if (bOkToFail && !HeightMipData)
	{
		OutData.Empty();
		return;
	}
#if LANDSCAPE_VALIDATE_DATA_ACCESS
	check(HeightMipData);
#endif
	int32 HeightmapSize = ((Component->SubsectionSizeQuads + 1) * Component->NumSubsections) >> MipLevel;
	OutData.Empty(FMath::Square(HeightmapSize));
	OutData.AddUninitialized(FMath::Square(HeightmapSize));

	for (int32 SubY = 0; SubY < HeightmapSize; SubY++)
	{
		// X/Y of the vertex we're looking at in component's coordinates.
		int32 CompY = SubY;

		// UV coordinates of the data offset into the texture
		int32 TexV = SubY + HeightmapComponentOffsetY;

		// Copy the data
		FMemory::Memcpy(&OutData[CompY * HeightmapSize], &HeightMipData[HeightmapComponentOffsetX + TexV * HeightmapStride], HeightmapSize * sizeof(FColor));
	}
}

bool FLandscapeComponentDataInterface::GetWeightmapTextureData(ULandscapeLayerInfoObject* InLayerInfo, TArray<uint8>& OutData, bool bInUseEditingWeightmap, bool bInRemoveSubsectionDuplicates)
{
	check(IsInParallelGameThread() || IsInGameThread());
	int32 LayerIdx = INDEX_NONE;
	const TArray<FWeightmapLayerAllocationInfo>& ComponentWeightmapLayerAllocations = Component->GetWeightmapLayerAllocations(bInUseEditingWeightmap);
	const TArray<UTexture2D*>& ComponentWeightmapTextures = Component->GetWeightmapTextures(bInUseEditingWeightmap);

	for (int32 Idx = 0; Idx < ComponentWeightmapLayerAllocations.Num(); Idx++)
	{
		if (ComponentWeightmapLayerAllocations[Idx].LayerInfo == InLayerInfo)
		{
			LayerIdx = Idx;
			break;
		}
	}
	if (LayerIdx < 0)
	{
		return false;
	}
	if (ComponentWeightmapLayerAllocations[LayerIdx].WeightmapTextureIndex >= ComponentWeightmapTextures.Num())
	{
		return false;
	}
	if (ComponentWeightmapLayerAllocations[LayerIdx].WeightmapTextureChannel >= 4)
	{
		return false;
	}

	// If requested to skip the duplicate row/col of texture data
	int32 WeightmapSize = bInRemoveSubsectionDuplicates ?
		((Component->SubsectionSizeQuads * Component->NumSubsections) + 1) >> MipLevel :
		((Component->SubsectionSizeQuads + 1) * Component->NumSubsections) >> MipLevel;
	
	OutData.Empty(FMath::Square(WeightmapSize));
	OutData.AddUninitialized(FMath::Square(WeightmapSize));

	// DataInterface Lock is a LockMipReadOnly on the texture
	const FColor* WeightMipData = (const FColor*)DataInterface.LockMipOrResetSource(ComponentWeightmapTextures[ComponentWeightmapLayerAllocations[LayerIdx].WeightmapTextureIndex], MipLevel);

	// Channel remapping
	int32 ChannelOffsets[4] = { (int32)STRUCT_OFFSET(FColor, R), (int32)STRUCT_OFFSET(FColor, G), (int32)STRUCT_OFFSET(FColor, B), (int32)STRUCT_OFFSET(FColor, A) };

	const uint8* SrcTextureData = (const uint8*)WeightMipData + ChannelOffsets[ComponentWeightmapLayerAllocations[LayerIdx].WeightmapTextureChannel];

	for (int32 i = 0; i < FMath::Square(WeightmapSize); i++)
	{
		// If removing subsection duplicates, convert vertex to texel index
		OutData[i] = bInRemoveSubsectionDuplicates ? SrcTextureData[VertexIndexToTexel(i) * sizeof(FColor)] : SrcTextureData[i * sizeof(FColor)];
	}

	DataInterface.UnlockMip(ComponentWeightmapTextures[ComponentWeightmapLayerAllocations[LayerIdx].WeightmapTextureIndex], MipLevel);
	return true;
}

// Deprecated
FColor* FLandscapeComponentDataInterface::GetXYOffsetData(int32 LocalX, int32 LocalY) const
{
	return nullptr;
}

FVector FLandscapeComponentDataInterface::GetLocalVertex(int32 LocalX, int32 LocalY) const
{
	const float ScaleFactor = (float)ComponentSizeQuads / (float)(ComponentSizeVerts - 1);
	return FVector(LocalX * ScaleFactor, LocalY * ScaleFactor, LandscapeDataAccess::GetLocalHeight(GetHeight(LocalX, LocalY)));
}

FVector FLandscapeComponentDataInterface::GetWorldVertex(int32 LocalX, int32 LocalY) const
{
	return Component->GetComponentTransform().TransformPosition(GetLocalVertex(LocalX, LocalY));
}

void FLandscapeComponentDataInterface::GetWorldTangentVectors(int32 LocalX, int32 LocalY, FVector& WorldTangentX, FVector& WorldTangentY, FVector& WorldTangentZ) const
{
	FColor* Data = GetHeightData(LocalX, LocalY);
	WorldTangentZ = LandscapeDataAccess::UnpackNormal(*Data);
	WorldTangentX = FVector(-WorldTangentZ.Z, 0.f, WorldTangentZ.X);
	WorldTangentY = FVector(0.f, WorldTangentZ.Z, -WorldTangentZ.Y);

	WorldTangentX = Component->GetComponentTransform().TransformVectorNoScale(WorldTangentX);
	WorldTangentY = Component->GetComponentTransform().TransformVectorNoScale(WorldTangentY);
	WorldTangentZ = Component->GetComponentTransform().TransformVectorNoScale(WorldTangentZ);
}

void FLandscapeComponentDataInterface::GetWorldPositionTangents(int32 LocalX, int32 LocalY, FVector& WorldPos, FVector& WorldTangentX, FVector& WorldTangentY, FVector& WorldTangentZ) const
{
	FColor* Data = GetHeightData(LocalX, LocalY);
	WorldTangentZ = LandscapeDataAccess::UnpackNormal(*Data);
	WorldTangentX = FVector(WorldTangentZ.Z, 0.f, -WorldTangentZ.X);
	WorldTangentY = WorldTangentZ ^ WorldTangentX;

	float Height = LandscapeDataAccess::UnpackHeight(*Data);

	const float ScaleFactor = (float)ComponentSizeQuads / (float)(ComponentSizeVerts - 1);
	WorldPos = Component->GetComponentTransform().TransformPosition(FVector(LocalX * ScaleFactor, LocalY * ScaleFactor, Height));
	WorldTangentX = Component->GetComponentTransform().TransformVectorNoScale(WorldTangentX);
	WorldTangentY = Component->GetComponentTransform().TransformVectorNoScale(WorldTangentY);
	WorldTangentZ = Component->GetComponentTransform().TransformVectorNoScale(WorldTangentZ);
}

int32 FLandscapeComponentDataInterface::GetHeightmapSizeX(int32 MipIndex) const
{
	check(IsInParallelGameThread() || IsInGameThread());
	return Component->GetHeightmap(bWorkOnEditingLayer)->Source.GetSizeX() >> MipIndex;
}

int32 FLandscapeComponentDataInterface::GetHeightmapSizeY(int32 MipIndex) const
{
	check(IsInParallelGameThread() || IsInGameThread());
	return Component->GetHeightmap(bWorkOnEditingLayer)->Source.GetSizeY() >> MipIndex;
}

#endif // WITH_EDITOR
