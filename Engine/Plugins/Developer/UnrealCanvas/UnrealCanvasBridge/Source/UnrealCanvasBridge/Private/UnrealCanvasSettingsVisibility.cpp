// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSettingsVisibility.h"

#include "Misc/CommandLine.h"
#include "Misc/EngineBuildSettings.h"
#include "Misc/Parse.h"
#include "UnrealCanvasBridgeSettings.h"

namespace UE::UnrealCanvasBridge
{
	bool ListsAllBuildSettings()
	{
		return FEngineBuildSettings::IsInternalBuild() && !FParse::Param(FCommandLine::Get(), TEXT("UnrealCanvasPublicBuild"));
	}

	FUnrealCanvasSettingsVisibility DecideSettingsVisibility(
		bool bListAll,
		const UUnrealCanvasBridgeSettings& Settings)
	{
		FUnrealCanvasSettingsVisibility Visibility;
		if (bListAll)
		{
			return Visibility;
		}

		// These engines read the public release store whatever Build Source, Artifactory Server URL and
		// Builds Search Paths hold (GetEffectiveBuildSource), so listing them would offer a choice that does nothing.
		Visibility.bBuildSource = false;

		// A second version alone does not list it: that would be an earlier release still installed after
		// an update, and picking it is a rollback, which these engines do not offer.
		Visibility.bVersionSelection = Settings.VersionSelectionMode != EUnrealCanvasVersionSelectionMode::Latest
			|| Settings.bShowPreviewBuilds
			|| Settings.bShowVersionToolbar;

		Visibility.bDeveloperMode = Settings.bUseDeveloperMode;
		return Visibility;
	}
}
