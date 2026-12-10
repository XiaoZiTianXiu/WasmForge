// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMediaReader.h"
#include "IMediaRWFactory.h"

#include "Dom/JsonObject.h"

class FMHAICalibrationReaderHelpers
{
public:

	static void RegisterReaders(class FMediaRWManager& InManager);
};

class FMHAICalibrationReaderFactory : public ICalibrationReaderFactory
{
public:

	virtual TUniquePtr<ICalibrationReader> CreateCalibrationReader() override;
};

class FMHAICalibrationReader : public ICalibrationReader
{
public:

	virtual TOptional<FText> Open(const FString& InFileName) override;
	virtual TOptional<FText> Close() override;

	virtual TValueOrError<TUniquePtr<UE::CaptureManager::FMediaCalibrationSample>, FText> Next() override;

private:
	
	enum ESampleType
	{
		Depth = 0,
		Video,
		EndOfStream
	};

	EMediaOrientation ParseOrientation(int32 InOrientation);
	void SwitchSampleType();

	TSharedPtr<FJsonObject> JsonObject;
	ESampleType CurrentSampleType = ESampleType::Depth;
};