// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/TaskProgress.h"
#include "Async/StopToken.h"

#include "MediaSample.h"

struct FCaptureConvertDataNodeParams
{
	FString TakeOriginDirectory;
	TSharedPtr<UE::CaptureManager::FTaskProgress> TaskProgress;
	UE::CaptureManager::FStopToken StopToken;
};

struct FCaptureConvertVideoOutputParams
{
	FString ImageFileName = TEXT("frame");
	FString Format;
	UE::CaptureManager::EMediaTexturePixelFormat OutputPixelFormat = UE::CaptureManager::EMediaTexturePixelFormat::Undefined;
	EMediaOrientation Rotation = EMediaOrientation::Original;
};

struct FCaptureConvertAudioOutputParams
{
	FString AudioFileName = TEXT("audio");
	FString Format = TEXT("wav");
};

struct FCaptureConvertDepthOutputParams
{
	FString ImageFileName = TEXT("depth");
	bool bShouldCompressFiles = true;
	EMediaOrientation Rotation = EMediaOrientation::Original;
};

struct FCaptureConvertCalibrationOutputParams
{
	FString FileName = TEXT("calibration");
};
