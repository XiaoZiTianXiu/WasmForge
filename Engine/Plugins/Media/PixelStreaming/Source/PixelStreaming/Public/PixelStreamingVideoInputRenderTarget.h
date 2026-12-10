// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PixelStreamingVideoInputRHI.h"
#include "Widgets/SWindow.h"
#include "RHI.h"
#include "Delegates/IDelegateInstance.h"

class UTextureRenderTarget2D;

/*
 * Use this if you want to send the contents of a render target.
 */
class PIXELSTREAMING_API FPixelStreamingVideoInputRenderTarget : public FPixelStreamingVideoInputRHI
{
public:
	static TSharedPtr<FPixelStreamingVideoInputRenderTarget> Create(UTextureRenderTarget2D* Target);
	virtual ~FPixelStreamingVideoInputRenderTarget();

	virtual FString ToString() override;
private:
	FPixelStreamingVideoInputRenderTarget(UTextureRenderTarget2D* InTarget);
	void OnEndFrameRenderThread();

	UTextureRenderTarget2D* Target = nullptr;
	FDelegateHandle DelegateHandle;
};
