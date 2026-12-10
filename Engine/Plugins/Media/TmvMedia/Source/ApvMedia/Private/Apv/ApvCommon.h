// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

PRAGMA_DEFAULT_VISIBILITY_START
THIRD_PARTY_INCLUDES_START

#define OAPV_STATIC_DEFINE
#include "oapv/oapv.h"
#undef OAPV_STATIC_DEFINE

THIRD_PARTY_INCLUDES_END
PRAGMA_DEFAULT_VISIBILITY_END

namespace UE::ApvMedia
{
	/**
	 * Installs OpenAPV's process-wide callbacks: logging and CPU trace. Called once at module
	 * startup, before any codec instance exists. Memory callbacks are per instance (see GetApvMemoryOps).
	 */
	void InstallApvGlobalCallbacks();

	/**
	 * Returns the profile_idc of the UNCONST extension profile matching InProfileIdc, or
	 * InProfileIdc itself when it has no UNCONST counterpart.
	 *
	 * The UNCONST profiles (see the OpenApv fork's docs/profile_ext.md) relax the RFC 9924
	 * tile constraints: the minimum tile size drops to one macroblock and the 20x20 tile
	 * grid limit no longer applies. TMV needs them for the tile sizes the streaming path
	 * relies on above roughly 5K - a 16K frame cut into 256x256 tiles is a 60x34 grid.
	 * Bitstreams coded with an UNCONST profile do not conform to RFC 9924.
	 */
	inline int32 GetUnconstrainedProfileIdc(int32 InProfileIdc)
	{
		switch (InProfileIdc)
		{
		case OAPV_PROFILE_422_10:
			return OAPV_PROFILE_422_10_UNCONST;
		case OAPV_PROFILE_422_12:
			return OAPV_PROFILE_422_12_UNCONST;
		case OAPV_PROFILE_444_10:
			return OAPV_PROFILE_444_10_UNCONST;
		case OAPV_PROFILE_444_12:
			return OAPV_PROFILE_444_12_UNCONST;
		case OAPV_PROFILE_4444_10:
			return OAPV_PROFILE_4444_10_UNCONST;
		case OAPV_PROFILE_4444_12:
			return OAPV_PROFILE_4444_12_UNCONST;
		case OAPV_PROFILE_400_10:
			return OAPV_PROFILE_400_10_UNCONST;
		default:
			return InProfileIdc;
		}
	}
}
