// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureManagerPipelineNode.h"

#include "CaptureDataConverter.h"
#include "CaptureDataConverterNodeParams.h"

#include "IImageWrapperModule.h"
#include "CaptureManagerTakeMetadata.h"

class FCaptureValidationNode final : 
	public FCaptureManagerPipelineNode
{
public:

	FCaptureValidationNode(const FCaptureDataConverterParams& InParams,
						   const FTakeMetadata& InTakeMetadata);

private:

	static const FString TakeJsonFileName;

	virtual FResult Prepare() override;
	virtual FResult Run() override;
	virtual FResult Validate() override;

	static FResult CheckImages(const FString& InImagesPath, TOptional<EImageFormat> InFormat);
	static FResult CheckAudio(const FString& InExpectedFileName, const FString& InAudio);

	FCaptureDataConverterParams Params;
	FTakeMetadata TakeMetadata;
};