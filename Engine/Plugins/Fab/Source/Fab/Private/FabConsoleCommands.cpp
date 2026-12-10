// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FabAuthentication.h"
#include "FabBrowser.h"
#include "FabLog.h"
#include "FabSettings.h"
#include "Teds/FabMyFolderIntegration.h"

#include "HAL/IConsoleManager.h"
#include "Utilities/FabAssetsCache.h"

static FAutoConsoleCommand ConsoleCmd_FabShowSettings(
	TEXT("Fab.ShowSettings"),
	TEXT("Display the Fab settings window"),
	FConsoleCommandDelegate::CreateStatic(&FFabBrowser::ShowSettings)
);

static FAutoConsoleCommand ConsoleCmd_FabLogout(
	TEXT("Fab.Logout"),
	TEXT("Trigger a manual logout for Fab plugin"),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		FabAuthentication::DeletePersistentAuth();
	})
);

static FAutoConsoleCommand ConsoleCmd_FabLogin(
	TEXT("Fab.Login"),
	TEXT("Trigger a manual login for Fab plugin"),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		FabAuthentication::LoginUsingAccountPortal();
	})
);

static FAutoConsoleCommand ConsoleCmd_FabClearCache(
	TEXT("Fab.ClearCache"),
	TEXT("Clear download cache for Fab plugin"),
	FConsoleCommandDelegate::CreateStatic(&FFabAssetsCache::ClearCache)
);

static FAutoConsoleCommand ConsoleCmd_FabSetEnvironment(
	TEXT("Fab.SetEnvironment"),
	TEXT("Set Fab plugin environment"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.IsEmpty())
		{
			FAB_LOG("Need to provide a valid environment arg");
			return;
		}
		
		const FString& Environment = Args[0];
		EFabEnvironment NewEnvironment = EFabEnvironment::Prod;
		if (Environment.Equals(TEXT("prod"), ESearchCase::IgnoreCase))
		{
			NewEnvironment = EFabEnvironment::Prod;
		}
		else if (Environment.Equals(TEXT("gamedev"), ESearchCase::IgnoreCase))
		{
			NewEnvironment = EFabEnvironment::Gamedev;
		}
		else if (Environment.Equals(TEXT("local"), ESearchCase::IgnoreCase))
		{
			NewEnvironment = EFabEnvironment::Local;
		}
		else if (Environment.Equals(TEXT("mcptest"), ESearchCase::IgnoreCase))
		{
			NewEnvironment = EFabEnvironment::McpTest;
		}
		else
		{
			// Rejected before anything changes: switching signs the user out, which a typo must not do.
			FAB_LOGF_ERROR("Unknown Fab environment '%ls'. Use prod, gamedev, local or mcptest.", *Environment);
			return;
		}

		if (!GetMutableDefault<UFabSettings>()->SetEnvironment(NewEnvironment))
		{
			FAB_LOGF("Fab is already using the %ls environment.", *Environment);
			return;
		}

		// Without an EOS platform there is nothing to sign in to, so asking for a sign-in would mislead.
		if (!FabAuthentication::IsInitialized())
		{
			FAB_LOGF("Fab environment set to %ls. Requests now go to it, but sign-in is not available in this editor.", *Environment);
			return;
		}

		FAB_LOGF("Fab environment switched to %ls. Sign in again to use it.", *Environment);
	})
);

static FAutoConsoleCommand ConsoleCmd_FabTedsMyFolderIntegration(
	TEXT("Fab.TEDS.MyFolderIntegration"),
	TEXT("Loads the content of My Folder into TEDS for use in the editor, e.g. by the Content Browser."),
	FConsoleCommandWithArgsDelegate::CreateLambda(
		[](const TArray<FString>& Args)
		{
			if (!Args.IsEmpty())
			{
				if (int32 BatchSize = FCString::Atoi(*(Args[0])); BatchSize > 0)
				{
					FFabTedsMyFolderIntegration::QueueSyncRequest(static_cast<uint32>(BatchSize));
					return;
				}
			}
			FFabTedsMyFolderIntegration::QueueSyncRequest();
		})
);
