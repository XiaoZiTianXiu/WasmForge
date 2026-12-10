// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Encoder/ITmvMediaMuxerFactory.h"

class FTmvMediaMp4MuxerFactory : public ITmvMediaMuxerFactory
{
public:
	virtual ~FTmvMediaMp4MuxerFactory() override = default;

	// ITmvMediaMuxerFactory interface
	virtual FName GetName() const override;
	virtual FText GetDisplayName() const override;
	virtual TArray<FString> GetSupportedContainerFormats() const override;
	virtual FString GetFileExtension() const override;
	virtual TSharedPtr<ITmvMediaMuxer, ESPMode::ThreadSafe> CreateMuxer() override;
};

/**
 * Same container as TMV, written as .mp4 so that other applications open it. Mips, if enabled, are non-primary APV
 * frames, which decoders that don't use them skip; they only make the file larger.
 */
class FTmvMediaApvMp4MuxerFactory : public FTmvMediaMp4MuxerFactory
{
public:
	// ITmvMediaMuxerFactory interface
	virtual FName GetName() const override;
	virtual FText GetDisplayName() const override;
	virtual TArray<FString> GetSupportedContainerFormats() const override;
	virtual FString GetFileExtension() const override;
};
