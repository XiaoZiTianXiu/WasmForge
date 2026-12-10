// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// These are the included files you need to use any native Razer Chroma SDK types
// to actually call into their API to set any lighting effects.

#if RAZER_CHROMA_SUPPORT

#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include "RazerChromaSDK/RzChromaSDKDefines.h"
#include "RazerChromaSDK/RzChromaSDKTypes.h"
#include "RazerChromaSDK/RzErrors.h"
THIRD_PARTY_INCLUDES_END
#include "Microsoft/HideMicrosoftPlatformTypes.h"

#endif	// #if RAZER_CHROMA_SUPPORT