// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterEditorSettings.h"

#include "DisplayClusterEditorEngine.h"
#include "DisplayClusterEditorLog.h"
#include "DisplayClusterGameEngine.h"
#include "DisplayClusterPlayerInput.h"
#include "DisplayClusterViewportClient.h"
#include "EnhancedPlayerInput.h"
#include "GeneralProjectSettings.h"

#include "Editor/UnrealEdEngine.h"
#include "Engine/GameEngine.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/InputSettings.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Serialization/JsonSerializerMacros.h"


void UDisplayClusterEditorSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	SaveConfig();

	const FString DefaultEnginePath = FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("DefaultEngine.ini"));
	const FString DefaultGamePath   = FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("DefaultGame.ini"));
	const FString DefaultInputPath  = FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("DefaultInput.ini"));

	// Reset read-only flag from the config files; this object's own settings are saved to DefaultEngine.ini too
	{
		const FString* ConfigFiles[] = { &DefaultEnginePath, &DefaultGamePath, &DefaultInputPath };

		for (const FString* ConfigFile : ConfigFiles)
		{
			if (FPlatformFileManager::Get().GetPlatformFile().IsReadOnly(**ConfigFile))
			{
				FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(**ConfigFile, false);
			}
		}
	}

	// The flushes below write GConfig's whole copy of DefaultEngine.ini. Refresh it first, so changes saved to the file
	// since it was read (this object's section, or other settings saved from the Project Settings window) survive.
	GConfig->LoadFile(DefaultEnginePath);

	if (PropertyChangedEvent.Property != nullptr)
	{
		const FName PropertyName = PropertyChangedEvent.Property->GetFName();

		if (PropertyName == GET_MEMBER_NAME_CHECKED(UDisplayClusterEditorSettings, bEnabled))
		{
			// DefaultEngine.ini
			{
				// GameEngine
				{
					const UClass* const Class2Set = bEnabled ? UDisplayClusterGameEngine::StaticClass() : UGameEngine::StaticClass();
					GConfig->SetString(TEXT("/Script/Engine.Engine"), TEXT("GameEngine"), *Class2Set->GetPathName(), DefaultEnginePath);
				}

				// UnrealEdEngine
				{
					const UClass* const Class2Set = bEnabled ? UDisplayClusterEditorEngine::StaticClass() : UUnrealEdEngine::StaticClass();
					GConfig->SetString(TEXT("/Script/Engine.Engine"), TEXT("UnrealEdEngine"), *Class2Set->GetPathName(), DefaultEnginePath);
				}

				// GameViewportClientClassName
				{
					
					const UClass* const Class2Set = bEnabled ? UDisplayClusterViewportClient::StaticClass() : UGameViewportClient::StaticClass();
					GConfig->SetString(TEXT("/Script/Engine.Engine"), TEXT("GameViewportClientClassName"), *Class2Set->GetPathName(), DefaultEnginePath);
				}

				// Other engine settings
				{
					GConfig->SetBool(TEXT("/Script/Engine.UserInterfaceSettings"), TEXT("bAllowHighDPIInGameMode"),     true, DefaultEnginePath);
					GConfig->SetBool(TEXT("/Script/Engine.UserInterfaceSettings"), TEXT("bAllowHighDpiWhenUnattended"), true, DefaultEnginePath);
				}

				GConfig->Flush(true, DefaultEnginePath);
				GConfig->LoadFile(DefaultEnginePath);
			}

			// DefaultGame.ini
			if (UGeneralProjectSettings* GeneralProjectSettings = GetMutableDefault<UGeneralProjectSettings>())
			{
				GeneralProjectSettings->bUseBorderlessWindow = bEnabled;
				GeneralProjectSettings->SaveConfig();
				GeneralProjectSettings->TryUpdateDefaultConfigFile();
			}

			// DefaultInput.ini
			if (UInputSettings* InputSettings = GetMutableDefault<UInputSettings>())
			{
				UClass* const Class2Set = bEnabled ? UDisplayClusterPlayerInput::StaticClass() : UEnhancedPlayerInput::StaticClass();
				InputSettings->SetDefaultPlayerInputClass(Class2Set);
				InputSettings->SaveConfig();
				InputSettings->TryUpdateDefaultConfigFile();
			}
		}
		else if (PropertyName == GET_MEMBER_NAME_CHECKED(UDisplayClusterEditorSettings, bClusterReplicationEnabled))
		{
			if (bClusterReplicationEnabled)
			{
				FJsonSerializableArray NetDriverDefinitions;
				NetDriverDefinitions.Add(TEXT("(DefName=GameNetDriver,DriverClassName=/Script/DisplayClusterReplication.DisplayClusterNetDriver,DriverClassNameFallback=/Script/OnlineSubsystemUtils.IpNetDriver)"));
				NetDriverDefinitions.Add(TEXT("(DefName=DemoNetDriver,DriverClassName=/Script/Engine.DemoNetDriver,DriverClassNameFallback=/Script/Engine.DemoNetDriver)"));

				GConfig->SetArray(TEXT("/Script/Engine.GameEngine"), TEXT("+NetDriverDefinitions"), NetDriverDefinitions, DefaultEnginePath);
				GConfig->SetString(TEXT("/Script/DisplayClusterReplication.DisplayClusterNetDriver"), TEXT("NetConnectionClassName"), TEXT("DisplayClusterReplication.DisplayClusterNetConnection"), DefaultEnginePath);
			}
			else
			{
				GConfig->RemoveKey(TEXT("/Script/Engine.GameEngine"), TEXT("!NetDriverDefinitions"), DefaultEnginePath);
				GConfig->RemoveKey(TEXT("/Script/Engine.GameEngine"), TEXT("+NetDriverDefinitions"), DefaultEnginePath);
				GConfig->RemoveKey(TEXT("/Script/DisplayClusterReplication.DisplayClusterNetDriver"), TEXT("NetConnectionClassName"), DefaultEnginePath);
			}

			GConfig->Flush(true, DefaultEnginePath);
			GConfig->LoadFile(DefaultEnginePath);
		}
	}

	// Persist like the Project Settings window does, so script edits outlive the session. This comes after the flushes
	// above, which would otherwise overwrite the section it writes.
	if (!TryUpdateDefaultConfigFile(FString(), false))
	{
		UE_LOGF(LogDisplayClusterEditor, Error, "Couldn't save the nDisplay settings to %ls (is it read-only?); the change applies to this session only", *GetDefaultConfigFilename());
	}

	// Keep GConfig's copy in step with the file, so the next flush of it keeps this object's section
	GConfig->LoadFile(DefaultEnginePath);
}
