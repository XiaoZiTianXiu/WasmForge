// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::LiveLinkHub::Private::RecordingVersions
{
	constexpr int32 InitialVersion = 1;
	/** Account for varying frame sizes and offsets. */
	constexpr int32 DynamicFrameSizes = 2;
	/** Timestamps serialized in bulk. */
	constexpr int32 BulkTimestamps = 3;
	/** Added oodle compression to serialized frame data. */
	constexpr int32 CompressionSupport = 4;

	/** The latest recording version. UPDATE IF ADDING NEW VERSIONS! */
	constexpr int32 Latest = CompressionSupport;
}
