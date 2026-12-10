// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "TraceServices/Model/Screenshot.h"

namespace TraceServices
{

class FScreenshotProvider
	: public IScreenshotProvider
{
public:
	explicit FScreenshotProvider(IAnalysisSession& Session);
	virtual ~FScreenshotProvider() = default;

	TSharedPtr<FScreenshot> AddScreenshot(uint32 Id);
	void AddScreenshotChunk(uint32 Id, uint32 ChunkNum, uint16 Size, const TArrayView<const uint8>& ChunkData);
	virtual const TSharedPtr<const FScreenshot> GetScreenshot(uint32 Id) const override;

private:
	TMap<uint32, TSharedPtr<FScreenshot>> Screenshots;
	IAnalysisSession& Session;
};

} // namespace TraceServices
