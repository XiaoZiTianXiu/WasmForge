// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameplayViewportClient.h"
#include "UnrealClient.h"

bool FGameplayViewportClient::InputChar(FViewport* const Viewport, const int32 ControllerId, const TCHAR Character)
{
	// Absorb all keys so game input events are not routed to the Slate editor frame
	return Viewport->IsSlateViewport() && Viewport->IsPlayInEditorViewport();
}

bool FGameplayViewportClient::IsFocused(FViewport* Viewport)
{
	return Viewport->HasFocus() || Viewport->HasMouseCapture();
}

bool FGameplayViewportClient::RequiresHitProxyStorage()
{
	// This is only true for editor VPCs
	return false;
}

bool FGameplayViewportClient::ShouldDPIScaleSceneCanvas() const
{
	// Scene View Family does its own DPI scaling
	return false;
}
