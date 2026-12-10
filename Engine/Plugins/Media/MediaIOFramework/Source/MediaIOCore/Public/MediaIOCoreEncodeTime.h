// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IMediaTextureSample.h"

#define UE_API MEDIAIOCORE_API

enum class EMediaIOCoreEncodePixelFormat
{
	A2B10G10R10,
	CharBGRA,
	CharUYVY,
	YUVv210,
	R210,
	/** 10-bit RGB at SMPTE levels (64-940), little-endian 2:10:10:10 with red in the low bits. */
	RGB10_LE,
	/** The RGB10_LE word layout at full range, within the codes SDI can carry (4-1019). */
	RGB10_LE_FULL,
	/** 16-bit 4:2:2: a Y plane followed by an interleaved CbCr plane of the same pitch, as NDI P216. */
	YUVP216,
};

class FMediaIOCoreEncodeTime
{
public:
	UE_API FMediaIOCoreEncodeTime(EMediaIOCoreEncodePixelFormat InFormat, void* InBuffer, uint32 InPitch, uint32 InWidth, uint32 InHeight, uint32 XOffset = 0, uint32 YOffset = 0);
	UE_API void Render(uint32 InHours, uint32 InMinutes, uint32 InSeconds, uint32 InFrames) const;

protected:
	using TColor = int32;
	UE_API void DrawChar(uint32 InX, uint32 InChar) const;
	UE_API void DrawTime(uint32 InX, uint32 InTime) const;
	UE_API void SetPixelScaled(uint32 InX, uint32 InY, bool InSet, uint32 InScale) const;
	UE_API void SetPixel(uint32 InX, uint32 InY, bool InSet) const;

	inline TColor& At(uint32 InX, uint32 InY) const
	{
		return *(reinterpret_cast<TColor*>(reinterpret_cast<char*>(Buffer) + (Pitch * InY)) + InX);
	}

protected:
	/** Pixel format */
	EMediaIOCoreEncodePixelFormat Format;

	/** Pointer to pixels */
	void* Buffer;

	/** Pitch of image */
	uint32 Pitch;

	/** Width of image */
	uint32 Width;

	/** Height of image */
	uint32 Height;

	/** X pixel offset of the rendered timecode. */
	uint32 XPixelOffset;

	/** Y pixel offset of the rendered timecode. */
	uint32 YPixelOffset;

protected:
	TColor ColorBlack;
	TColor ColorWhite;
};

#undef UE_API
