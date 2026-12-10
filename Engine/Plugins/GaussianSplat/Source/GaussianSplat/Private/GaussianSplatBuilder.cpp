// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GaussianSplatBuilder.h"
#include "GaussianSplatCommon.h"
#include "GaussianSplatRenderResource.h"
#include "Async/ParallelFor.h"
#include "CoreGlobals.h"

bool FGaussianSplatBuilder::IsValid() const
{
	const int32 NumSplats = GetNumSplats();
	return 
		NumSplats > 0 &&
		Bounds.IsValid &&
		SHData.Num() == NumSplats * GetSHDimension()
		;
}

int32 FGaussianSplatBuilder::GetNumSplats() const
{
	return BaseData.Num();
}

void FGaussianSplatBuilder::SetSHDegree(int32 InSHDegree)
{
	// We can only shrink the SH basis not grow so bail if this is a no-op
	const int32 NewSHDegree = FMath::Clamp(InSHDegree, 0, SHDegree);
	if (NewSHDegree == SHDegree)
	{
		return;
	}

	const int32 NewSHDimension = GaussianSplatCommon::GetSHDimension(NewSHDegree);
	const int32 OldSHDimension = GaussianSplatCommon::GetSHDimension(SHDegree);

	check(SHData.Num() == OldSHDimension * GetNumSplats());

	TArray<FVector3f> NewSHData;
	NewSHData.AddUninitialized(NewSHDimension * GetNumSplats());
	for (int32 iSplat = 0; iSplat < GetNumSplats(); ++iSplat)
	{
		int32 NewSHOffset = iSplat * NewSHDimension;
		int32 OldSHOffset = iSplat * OldSHDimension;
		for (int32 iCoef = 0; iCoef < NewSHDimension; ++iCoef)
		{
			NewSHData[NewSHOffset++] = SHData[OldSHOffset++];
		}
	}

	Swap(SHData, NewSHData);
	SHDegree = NewSHDegree;
}

int32 FGaussianSplatBuilder::GetSHDimension() const
{
	return GaussianSplatCommon::GetSHDimension(SHDegree);
}

uint64 FGaussianSplatBuilder::GetMaxBufferBytes()
{
	return MAX_uint32;
}

int64 FGaussianSplatBuilder::GetMaxSplatCount(int32 SHDimension, bool bQuantizedFormat)
{
	return int64(GetMaxBufferBytes() / FGaussianSplatRenderResource::GetSplatStrideForFormat(SHDimension, bQuantizedFormat));
}

uint64 FGaussianSplatBuilder::GetMaxDerivedDataSizeInBytes()
{
	return MaxDerivedDataSizeInBytes;
}

#if WITH_DEV_AUTOMATION_TESTS
void FGaussianSplatBuilder::SetMaxDerivedDataSizeInBytes(uint64 SizeInBytes)
{
	check(GIsAutomationTesting);
	MaxDerivedDataSizeInBytes = FMath::Clamp(SizeInBytes, uint64(1), uint64(MAX_int32 - 1));
}
#endif

uint64 FGaussianSplatBuilder::GetQuantizedDerivedDataSize(int32 NumSplats, int32 NumClusters, int32 SHDimension)
{
	const uint64 HeaderBytes =
		sizeof(int32)   // NumSplats
		+ sizeof(int32) // SHDegree
		+ sizeof(int32) // NumClusters
		+ sizeof(int32) // DataNum (number of uint32 elements)
		+ sizeof(FGaussianSplatFormatQuantized::PositionScaleBias)
		+ sizeof(FGaussianSplatFormatQuantized::ScaleScaleBias)
		+ sizeof(FGaussianSplatFormatQuantized::ColorScaleBias)
		+ sizeof(FGaussianSplatFormatQuantized::SHScaleBias);

	const uint64 ClusterBytes = uint64(NumClusters) * sizeof(FGaussianSplatCluster);
	const uint64 SplatBytes = uint64(NumSplats) * (4u + uint64(SHDimension)) * sizeof(uint32);
	return HeaderBytes + ClusterBytes + SplatBytes;
}

void FGaussianSplatBuilder::CalculateBounds()
{
	Bounds = FBox3f(EForceInit::ForceInitToZero);

	const int32 NumSplats = GetNumSplats();
	if (NumSplats > 0)
	{
		FVector3f BoundsMin = FVector3f(TNumericLimits<float>::Max());
		FVector3f BoundsMax = FVector3f(-TNumericLimits<float>::Max());

		bool bValid = false;
		const float ScaleFactor = GaussianSplatCommon::SplatBoundsScale;
		for (const FGaussianSplatFormatFloat::FBaseData& Splat : BaseData)
		{
			if (Splat.Position.ContainsNaN() || Splat.Scale.ContainsNaN())
			{
				continue;
			}

			const FVector3f Scale(ScaleFactor * Splat.Scale.GetAbsMax());
			BoundsMin = BoundsMin.ComponentMin(Splat.Position - Scale);
			BoundsMax = BoundsMax.ComponentMax(Splat.Position + Scale);
			bValid = true;
		}

		if (bValid)
		{
			Bounds = FBox3f(BoundsMin, BoundsMax);
		}
	}
}
