// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UDisplayClusterICVFXCameraComponent;


/**
 * Common camera logic for media
 */
class FDisplayClusterMediaCameraCommon
{
public:

	FDisplayClusterMediaCameraCommon(const FString& CameraId);
	virtual ~FDisplayClusterMediaCameraCommon() = default;

protected:

	/** Finds an ICVFX camera component by name, otherwise nullptr */
	UDisplayClusterICVFXCameraComponent* GetCameraComponent() const;

	/** Returns late OCIO parameters of the current camera */
	void GetLateOCIOParameters(bool& bOutLateOCIOEnabled, bool& bOutTransferPQ) const;

private:

	/** Checks whether any valid per-node OCIO configuration is set */
	bool HasAnyValidPerNodeOCIOConfiguration() const;

private:

	/** Holds ICVFX camera component name associated with this media adapter */
	const FString CameraId;
};
