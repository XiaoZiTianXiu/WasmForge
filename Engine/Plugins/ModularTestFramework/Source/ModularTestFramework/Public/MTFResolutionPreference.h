// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IModularTestResolver.h"

namespace UE::MTF
{
	// Resolves -MTF.ResolutionPreference=Local|Remote; unset when neither the override below nor the
	// command line specifies one, so resolvers fall back to their own default.
	MODULARTESTFRAMEWORK_API TOptional<EModularTestResolutionPreference> GetRequestedResolutionPreference();

	// Game-thread-only runtime override (e.g. from the editor UI); unset = use the cmdline value.
	MODULARTESTFRAMEWORK_API void SetRequestedResolutionPreferenceOverride(TOptional<EModularTestResolutionPreference> Override);

	// Parses "Local"/"Remote" (case-insensitive) as rendered by LexToString(); returns false for anything else, including an empty string.
	// Shared by the cmdline parse and FMTFWorkerConfigure's wire payload, so both agree on the same two spellings.
	MODULARTESTFRAMEWORK_API bool TryParseResolutionPreference(const FString& Text, EModularTestResolutionPreference& OutPreference);
}

// Renders Local/Remote for the -MTF.ResolutionPreference= cmdline switch, so subprocess launchers can forward it verbatim.
MODULARTESTFRAMEWORK_API const TCHAR* LexToString(EModularTestResolutionPreference Preference);
