// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "VCamOutputProviderBase.h"
#include "VCamOutputViewport.generated.h"

/** Adds a widget on top of the viewport locally. */
UCLASS(meta = (DisplayName = "Viewport Output Provider"))
class VCAMCORE_API UVCamOutputViewport : public UVCamOutputProviderBase
{
	GENERATED_BODY()
public:

	UVCamOutputViewport();
};
