// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterLaunchEditorProjectSettings.h"

#include "CoreGlobals.h"
#include "Misc/AutomationTest.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FDisplayClusterLaunchSettingsSpec, "DisplayCluster.Script.Settings.LaunchLogging", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FDisplayClusterLaunchSettingsSpec)

void FDisplayClusterLaunchSettingsSpec::Define()
{
	It("emits each logging entry in the -LogCmds value of launched nodes", [this]()
	{
		UDisplayClusterLaunchEditorProjectSettings* Settings = GetMutableDefault<UDisplayClusterLaunchEditorProjectSettings>();
		if (Settings == nullptr)
		{
			AddError(TEXT("The nDisplay Launch settings don't exist"));
			return;
		}

		// Changed in memory only (no PostEditChange), so nothing is saved
		const TArray<FDisplayClusterLaunchLoggingConstruct> OriginalLogging = Settings->Logging;

		Settings->Logging.Reset();
		TestEqual(TEXT("No entries give an empty value"), Settings->GetLogCommands(), FString());

		FDisplayClusterLaunchLoggingConstruct& Render = Settings->Logging.AddDefaulted_GetRef();
		Render.Category = TEXT("LogDisplayClusterRender");
		Render.VerbosityLevel = EDisplayClusterLaunchLogVerbosity::VeryVerbose;

		FDisplayClusterLaunchLoggingConstruct& Unnamed = Settings->Logging.AddDefaulted_GetRef();
		Unnamed.Category = NAME_None;

		FDisplayClusterLaunchLoggingConstruct& Sync = Settings->Logging.AddDefaulted_GetRef();
		Sync.Category = TEXT("LogDisplayClusterRenderSync");
		Sync.VerbosityLevel = EDisplayClusterLaunchLogVerbosity::Log;

		TestEqual(TEXT("Entries are emitted as 'Category Verbosity' pairs, skipping unnamed ones"), Settings->GetLogCommands(),
			FString(TEXT("LogDisplayClusterRender VeryVerbose, LogDisplayClusterRenderSync Log")));

		Settings->Logging = OriginalLogging;
	});

	It("reads logging entries saved before the verbosity became an enum class", [this]()
	{
		UScriptStruct* Struct = FDisplayClusterLaunchLoggingConstruct::StaticStruct();
		if (Struct == nullptr)
		{
			AddError(TEXT("FDisplayClusterLaunchLoggingConstruct has no reflection data"));
			return;
		}

		// The text DefaultDisplayClusterLaunch.ini holds
		FDisplayClusterLaunchLoggingConstruct Entry;
		const TCHAR* const SavedText = TEXT("(Category=\"LogDisplayClusterRenderSync\",VerbosityLevel=Log)");
		TestNotNull(TEXT("The saved entry imports"), Struct->ImportText(SavedText, &Entry, nullptr, PPF_None, GLog, Struct->GetName()));
		TestEqual(TEXT("The category imports"), Entry.Category.ToString(), FString(TEXT("LogDisplayClusterRenderSync")));
		TestEqual(TEXT("The verbosity imports by name"), static_cast<int32>(Entry.VerbosityLevel), static_cast<int32>(EDisplayClusterLaunchLogVerbosity::Log));
	});
}

#endif
