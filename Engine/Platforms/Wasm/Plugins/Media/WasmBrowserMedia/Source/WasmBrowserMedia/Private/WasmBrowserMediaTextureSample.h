// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "IMediaTextureSample.h"

/**
 * CPU-backed RGBA8 video frame sample produced by the browser <video> element.
 * Uploaded through UE's standard UMediaTexture -> RHIUpdateTexture2D -> WebGPURHI path.
 */
class FWasmBrowserMediaTextureSample final : public IMediaTextureSample
{
public:
	bool Initialize(TArray<uint8>&& InPixels, const FIntPoint& InDim, const FTimespan& InTime, const FTimespan& InDuration)
	{
		if (InDim.X <= 0 || InDim.Y <= 0)
		{
			return false;
		}

		const int64 ExpectedBytes = int64(InDim.X) * int64(InDim.Y) * 4;
		if (InPixels.Num() < ExpectedBytes)
		{
			return false;
		}

		Pixels = MoveTemp(InPixels);
		Dim = InDim;
		Time = InTime;
		Duration = InDuration;
		return true;
	}

	virtual const void* GetBuffer() override
	{
		return Pixels.GetData();
	}

	virtual FIntPoint GetDim() const override
	{
		return Dim;
	}

	virtual FTimespan GetDuration() const override
	{
		return Duration;
	}

	virtual EMediaTextureSampleFormat GetFormat() const override
	{
		return EMediaTextureSampleFormat::CharRGBA;
	}

	virtual FIntPoint GetOutputDim() const override
	{
		return Dim;
	}

	virtual uint32 GetStride() const override
	{
		return static_cast<uint32>(Dim.X) * 4u;
	}

#if WITH_ENGINE
	virtual FRHITexture* GetTexture() const override
	{
		return nullptr;
	}
#endif

	virtual FMediaTimeStamp GetTime() const override
	{
		return FMediaTimeStamp(Time);
	}

	virtual bool IsCacheable() const override
	{
		return false;
	}

	virtual bool IsOutputSrgb() const override
	{
		return true;
	}

private:
	TArray<uint8> Pixels;
	FIntPoint Dim = FIntPoint::ZeroValue;
	FTimespan Time = FTimespan::Zero();
	FTimespan Duration = FTimespan::Zero();
};
