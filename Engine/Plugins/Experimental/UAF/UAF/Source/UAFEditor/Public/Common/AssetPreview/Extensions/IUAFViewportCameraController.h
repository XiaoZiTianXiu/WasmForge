// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::UAF::Editor
{

/**
 * Experimental. May be removed / relocated whenever we switch to the future generic content
 * browser IAssetPreviewCustomization API.
 *
 * Optional interface for asset previews that want to support camera control extensions.
 */
class IUAFViewportCameraController
{
public:

	virtual ~IUAFViewportCameraController() = default;

	/** Location of the actor / preview target the camera should follow. */
	virtual FVector GetTrackedActorLocation() const { return FVector::ZeroVector; }

	/** Current viewport camera world-space location. */
	virtual FVector GetCameraLocation() const { return FVector::ZeroVector; }

	/** Set the viewport camera world-space location. */
	virtual void SetCameraLocation(FVector InLocation) {}
};

} // namespace UE::UAF::Editor
