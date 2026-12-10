// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PixelStreamingVideoInputRHI.h"
#include "Widgets/SWindow.h"
#include "RHI.h"
#include "Slate/SlateViewportProvider.h"
#include "Delegates/IDelegateInstance.h"

/*
 * Use this if you want to send the UE backbuffer as video input.
 */
class PIXELSTREAMING_API FPixelStreamingVideoInputBackBuffer : public FPixelStreamingVideoInputRHI
{
public:
	static TSharedPtr<FPixelStreamingVideoInputBackBuffer> Create();
	virtual ~FPixelStreamingVideoInputBackBuffer();

	virtual FString ToString() override;
private:
	FPixelStreamingVideoInputBackBuffer() = default;

	void OnBackBufferReady(SWindow& SlateWindow, ISlateViewportProvider& ViewportProvider);

	FDelegateHandle DelegateHandle;
};
