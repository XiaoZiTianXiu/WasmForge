// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMediaReader.h"
#include "IMediaRWFactory.h"

#include "GenericPlatform/GenericPlatformFile.h"

class FImageSequenceReaderHelper
{
public:

	static void RegisterReaders(class FMediaRWManager& InManager);
};

class FImageSequenceReaderFactory final : public IVideoReaderFactory
{
public:

	virtual TUniquePtr<IVideoReader> CreateVideoReader() override;
};

class FImageSequenceReader final : public IVideoReader
{
public:

	FImageSequenceReader();
	virtual ~FImageSequenceReader() override;

	virtual TOptional<FText> Open(const FString& InDirectoryPath) override;
	virtual TOptional<FText> Close() override;

	virtual TValueOrError<TUniquePtr<UE::CaptureManager::FMediaTextureSample>, FText> Next() override;

	// Duration and Frame Rate will be set to number of frames and 1 frame per second
	virtual FTimespan GetDuration() const override;
	virtual FIntPoint GetDimensions() const override;
	virtual FFrameRate GetFrameRate() const override;

private:

	TArray<FString> ImagePaths;
	FIntPoint Dimensions;
	std::atomic_int CurrentFrameNumber = 0;
};