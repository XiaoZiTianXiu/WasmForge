// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFResolutionPreference.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace UE::MTF
{
	// Game-thread-only; the UI combo box and every resolution consumer (mounting, discovery, worker launch) run on the GT, so no locking.
	static TOptional<EModularTestResolutionPreference> GResolutionPreferenceOverride;

	void SetRequestedResolutionPreferenceOverride(TOptional<EModularTestResolutionPreference> Override)
	{
		check(IsInGameThread());

		GResolutionPreferenceOverride = Override;
	}

	bool TryParseResolutionPreference(const FString& Text, EModularTestResolutionPreference& OutPreference)
	{
		if (Text.Equals(TEXT("Local"), ESearchCase::IgnoreCase))
		{
			OutPreference = EModularTestResolutionPreference::Local;
			return true;
		}
		if (Text.Equals(TEXT("Remote"), ESearchCase::IgnoreCase))
		{
			OutPreference = EModularTestResolutionPreference::Remote;
			return true;
		}
		return false;
	}

	TOptional<EModularTestResolutionPreference> GetRequestedResolutionPreference()
	{
		if (GResolutionPreferenceOverride.IsSet())
		{
			return GResolutionPreferenceOverride;
		}

		static const TOptional<EModularTestResolutionPreference> CommandLinePreference = []() -> TOptional<EModularTestResolutionPreference>
		{
			FString PreferenceStr;
			EModularTestResolutionPreference Parsed;
			if (FParse::Value(FCommandLine::Get(), TEXT("-MTF.ResolutionPreference="), PreferenceStr) && TryParseResolutionPreference(PreferenceStr, Parsed))
			{
				return Parsed;
			}
			return TOptional<EModularTestResolutionPreference>();
		}();

		return CommandLinePreference;
	}
}

const TCHAR* LexToString(EModularTestResolutionPreference Preference)
{
	switch (Preference)
	{
	case EModularTestResolutionPreference::Local: return TEXT("Local");
	case EModularTestResolutionPreference::Remote: return TEXT("Remote");
	default: checkNoEntry(); return TEXT("");
	}
}
