// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaGameViewportMediaCapture.h"

#include "AvaGameViewportMediaOutput.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Slate/SceneViewport.h"
#include "TextureResource.h"

bool UAvaGameViewportMediaCapture::InitializeCapture()
{
	return true;
}

bool UAvaGameViewportMediaCapture::PostInitializeCaptureViewport(TSharedPtr<FSceneViewport>& InSceneViewport)
{
	SetState(EMediaCaptureState::Capturing);
	return true;
}

bool UAvaGameViewportMediaCapture::PostInitializeCaptureRenderTarget(UTextureRenderTarget2D* InRenderTarget)
{
	SetState(EMediaCaptureState::Capturing);
	return true;
}