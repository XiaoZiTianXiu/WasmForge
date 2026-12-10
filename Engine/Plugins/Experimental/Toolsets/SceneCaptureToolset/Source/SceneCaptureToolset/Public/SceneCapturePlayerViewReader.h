// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Camera/CameraTypes.h"

class APlayerController;

namespace UE::SceneCaptureToolset
{
	/** Returns a player controller's current camera view. */
	using FPlayerViewReader = FMinimalViewInfo (*)(const APlayerController&);

	/** Overrides how USceneCaptureToolset::ListViews reads player camera views. Game thread only. */
	SCENECAPTURETOOLSET_API void SetPlayerViewReader(FPlayerViewReader InReader);
}
