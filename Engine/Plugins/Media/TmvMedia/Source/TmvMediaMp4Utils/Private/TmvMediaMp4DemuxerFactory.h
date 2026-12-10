// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Decoder/ITmvMediaDemuxerFactory.h"

class FTmvMediaMp4DemuxerFactory : public ITmvMediaDemuxerFactory
{
public:
	virtual ~FTmvMediaMp4DemuxerFactory() override = default;

	// ITmvMediaDemuxerFactory interface
	virtual FName GetName() const override;
	virtual FText GetDisplayName() const override;
	virtual TArray<FString> GetSupportedContainerFormats() const override;
	virtual TSharedPtr<ITmvMediaDemuxer, ESPMode::ThreadSafe> CreateDemuxer() override;
};
