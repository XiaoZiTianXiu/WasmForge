// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "UObject/UObjectGlobals.h"
#include "UnrealCanvasBridgeSettings.h"
#include "UnrealCanvasSettingsVisibility.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasSettingsVisibilityTest,
	"UnrealCanvas.Settings.Visibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasSettingsVisibilityTest::RunTest(const FString& Parameters)
{
	using UE::UnrealCanvasBridge::DecideSettingsVisibility;
	using UE::UnrealCanvasBridge::FUnrealCanvasSettingsVisibility;

	const FString InstallRoot = TEXT("C:/Canvas/Builds");

	// One build in the install folder, whatever this machine's own settings hold.
	auto MakeSingleBuildSettings = [&InstallRoot]()
	{
		UUnrealCanvasBridgeSettings* Settings = NewObject<UUnrealCanvasBridgeSettings>();
		Settings->VersionSelectionMode = EUnrealCanvasVersionSelectionMode::Latest;
		Settings->bShowPreviewBuilds = false;
		Settings->bShowVersionToolbar = false;
		Settings->BuildSource = EUnrealCanvasBuildSource::Releases;
		Settings->ArtifactoryServerUrl.Empty();
		Settings->BuildsSearchPaths = { InstallRoot };
		Settings->bUseDeveloperMode = false;
		return Settings;
	};

	auto TestGroups = [this](
		const TCHAR* What,
		const FUnrealCanvasSettingsVisibility& Actual,
		bool bVersionSelection,
		bool bBuildSource,
		bool bDeveloperMode)
	{
		TestEqual(*FString::Printf(TEXT("%s: version selection"), What), Actual.bVersionSelection, bVersionSelection);
		TestEqual(*FString::Printf(TEXT("%s: build source"), What), Actual.bBuildSource, bBuildSource);
		TestEqual(*FString::Printf(TEXT("%s: developer mode"), What), Actual.bDeveloperMode, bDeveloperMode);
	};

	UUnrealCanvasBridgeSettings* Settings = MakeSingleBuildSettings();
	TestGroups(TEXT("list all"), DecideSettingsVisibility(/*bListAll=*/true, *Settings), true, true, true);
	TestGroups(TEXT("one build"), DecideSettingsVisibility(/*bListAll=*/false, *Settings), false, false, false);
	TestEqual(TEXT("an internal build starts on local paths"),
		UUnrealCanvasBridgeSettings::GetDefaultBuildSource(/*bInternalBuild=*/true), EUnrealCanvasBuildSource::LocalPaths);
	TestEqual(TEXT("any other build starts on the public releases"),
		UUnrealCanvasBridgeSettings::GetDefaultBuildSource(/*bInternalBuild=*/false), EUnrealCanvasBuildSource::Releases);
	for (const EUnrealCanvasBuildSource Saved : { EUnrealCanvasBuildSource::LocalPaths, EUnrealCanvasBuildSource::Artifactory, EUnrealCanvasBuildSource::Releases })
	{
		TestEqual(TEXT("an internal build uses the saved build source"),
			UUnrealCanvasBridgeSettings::ResolveBuildSource(/*bInternalBuild=*/true, Saved), Saved);
		TestEqual(TEXT("any other build uses the public releases whatever was saved"),
			UUnrealCanvasBridgeSettings::ResolveBuildSource(/*bInternalBuild=*/false, Saved), EUnrealCanvasBuildSource::Releases);
	}

	Settings->BuildsSearchPaths = { InstallRoot.Replace(TEXT("/"), TEXT("\\")) };
	TestGroups(TEXT("install folder, other separators"), DecideSettingsVisibility(/*bListAll=*/false, *Settings), false, false, false);
	Settings->BuildsSearchPaths.Empty();
	TestGroups(TEXT("empty folder list"), DecideSettingsVisibility(/*bListAll=*/false, *Settings), false, false, false);

	Settings = MakeSingleBuildSettings();
	Settings->VersionSelectionMode = EUnrealCanvasVersionSelectionMode::Pinned;
	TestGroups(TEXT("pinned"), DecideSettingsVisibility(/*bListAll=*/false, *Settings), true, false, false);

	Settings = MakeSingleBuildSettings();
	Settings->bShowPreviewBuilds = true;
	TestGroups(TEXT("preview builds"), DecideSettingsVisibility(/*bListAll=*/false, *Settings), true, false, false);

	Settings = MakeSingleBuildSettings();
	Settings->bShowVersionToolbar = true;
	TestGroups(TEXT("version toolbar"), DecideSettingsVisibility(/*bListAll=*/false, *Settings), true, false, false);

	// Nothing saved in the build source group lists it: these engines do not read it.
	Settings = MakeSingleBuildSettings();
	Settings->BuildSource = EUnrealCanvasBuildSource::Artifactory;
	TestGroups(TEXT("build server chosen"), DecideSettingsVisibility(/*bListAll=*/false, *Settings), false, false, false);

	Settings = MakeSingleBuildSettings();
	Settings->BuildSource = EUnrealCanvasBuildSource::LocalPaths;
	TestGroups(TEXT("local paths chosen"), DecideSettingsVisibility(/*bListAll=*/false, *Settings), false, false, false);

	Settings = MakeSingleBuildSettings();
	Settings->ArtifactoryServerUrl = TEXT("https://example.invalid/builds");
	TestGroups(TEXT("build server URL"), DecideSettingsVisibility(/*bListAll=*/false, *Settings), false, false, false);

	Settings = MakeSingleBuildSettings();
	Settings->BuildsSearchPaths.Add(TEXT("D:/Shared/Builds"));
	TestGroups(TEXT("another builds folder"), DecideSettingsVisibility(/*bListAll=*/false, *Settings), false, false, false);

	Settings = MakeSingleBuildSettings();
	Settings->bUseDeveloperMode = true;
	TestGroups(TEXT("developer mode"), DecideSettingsVisibility(/*bListAll=*/false, *Settings), false, false, true);

	return true;
}

#endif // WITH_AUTOMATION_TESTS
