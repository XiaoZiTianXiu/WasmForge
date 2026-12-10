// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMediaTextureSampleConverter.h"
#include "SharedMemoryMediaPlayer.h"

class FSharedMemoryMediaPlayer;

class FSharedMemoryMediaTextureSampleConverter : public IMediaTextureSampleConverter
{
public:

	/** The player that this converter will check back with for just in time sample render purposes */
	FSharedMemoryMediaPlayer* Player = nullptr;

public:

	//~ Begin IMediaTextureSampleConverter interface
	virtual uint32 GetConverterInfoFlags() const override
	{
		return ConverterInfoFlags_PreprocessOnly;
	}

	virtual bool Convert(FRHICommandListImmediate& RHICmdList, FTextureRHIRef& InDstTexture, const FConversionHints& Hints) override
	{
		if (!Player)
		{
			return false;
		}

		Player->JustInTimeSampleRender(RHICmdList);

		return true;
	}
	//~ End IMediaTextureSampleConverter interface
};
