// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 *	Captured view for the CSM shadow-depth freeze flow. Gameplay-side code constructs one of these
 *	on the game thread and pushes it via FSceneInterface::SetShadowDepthCaptureView; the renderer
 *	stores it on FCSMSceneExtension keyed by FLightSceneId, and the directional-cascade math threads
 *	it through as an optional override when fitting cascades / setting up scissor / gating the freeze.
 *
 *	POD. Lives in the Renderer module so this feature's implementation detail does not leak into the
 *	public Engine surface; gameplay producers see it only through Renderer's public include path.
 */
struct FShadowDepthCaptureView
{
	FMatrix WorldToView;
	FMatrix ViewToClip;
	FVector ViewOrigin;
	float   NearClippingDistance = 0.f;
};
