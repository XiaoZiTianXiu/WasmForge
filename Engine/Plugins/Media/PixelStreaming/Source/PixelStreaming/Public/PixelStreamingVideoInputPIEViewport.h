// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PixelStreamingVideoInputRHI.h"

class FViewport;

/*
 * An extension of the back buffer input that can handle PIE sessions. Primarily to be used in blueprints
 */
class PIXELSTREAMING_API FPixelStreamingVideoInputPIEViewport : public FPixelStreamingVideoInputRHI
{
public:
	static TSharedPtr<FPixelStreamingVideoInputPIEViewport> Create();
	virtual ~FPixelStreamingVideoInputPIEViewport();

	virtual FString ToString() override;

private:
	FPixelStreamingVideoInputPIEViewport() = default;

	void OnViewportRendered(FViewport* InViewport);

	FDelegateHandle DelegateHandle;
};
