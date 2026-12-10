// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

/**
 * Enums for different XR (Extended Reality) Systems that can be used with Pixel Streaming.
 */
enum class EPixelStreaming2XRSystem : uint8
{
	/** The XR system is unknown or not specified. */
	Unknown,
	/** HTC Vive XR system. */
	HTCVive,
	/** Oculus Quest XR system. */
	Quest,
};