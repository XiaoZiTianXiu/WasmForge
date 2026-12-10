// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ViewportClient.h"

/** Defines behavior of viewport clients that draw the contents of a UGameInstance world. */
class FGameplayViewportClient : public FCommonViewportClient
{
public:
	// FViewportClient interface
	ENGINE_API virtual bool InputChar(FViewport* const Viewport, const int32 ControllerId, const TCHAR Character) override;
	ENGINE_API virtual bool IsFocused(FViewport* Viewport) override;
	ENGINE_API virtual bool RequiresHitProxyStorage() override;
	ENGINE_API virtual bool ShouldDPIScaleSceneCanvas() const override;
	// ~FViewportClient interface
};
