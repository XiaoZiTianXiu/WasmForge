// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMediaReader.h"
#include "IMediaRWFactory.h"

#include "Dom/JsonObject.h"

class FOpenCvCalibrationReaderHelpers
{
public:

	static void RegisterReaders(class FMediaRWManager& InManager);
};

class FOpenCvCalibrationReaderFactory : public ICalibrationReaderFactory
{
public:

	virtual TUniquePtr<ICalibrationReader> CreateCalibrationReader() override;
};

class FOpenCvCalibrationReader : public ICalibrationReader
{
public:

	virtual TOptional<FText> Open(const FString& InFileName) override;
	virtual TOptional<FText> Close() override;

	virtual TValueOrError<TUniquePtr<UE::CaptureManager::FMediaCalibrationSample>, FText> Next() override;

private:

	TArray<TSharedPtr<FJsonValue>> JsonArray;
	std::atomic_int ArrayIndex = 0;
};