// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFPluginMountGameFeatureObserver.h"

#include "GameFeaturesSubsystem.h"
#include "Interfaces/IPluginManager.h"
#include "ModularTestLog.h"
#include "MTFPluginMount.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	TStrongObjectPtr<UMTFPluginMountGameFeatureObserver> GInstance;
}

void UMTFPluginMountGameFeatureObserver::EnsureRegistered()
{
	check(IsInGameThread());

	if (GInstance)
	{
		return;
	}

	GInstance.Reset(NewObject<UMTFPluginMountGameFeatureObserver>());
	UGameFeaturesSubsystem::Get().AddObserver(GInstance.Get(), UGameFeaturesSubsystem::EObserverPluginStateUpdateMode::CurrentAndFuture);
}

void UMTFPluginMountGameFeatureObserver::Shutdown()
{
	check(IsInGameThread());

	if (!GInstance)
	{
		return;
	}

	UGameFeaturesSubsystem::Get().RemoveObserver(GInstance.Get());
	GInstance.Reset();
}

void UMTFPluginMountGameFeatureObserver::OnGameFeaturePreMounting(const FString& PluginName, const FGameFeaturePluginIdentifier& PluginIdentifier, FGameFeaturePreMountingContext& Context)
{
	// Registering here lets MountRequiredPlugins/PrepareTestCompanionContent read this plugin's own descriptor early.
	const bool bWasAlreadyKnown = IPluginManager::Get().FindPlugin(PluginName).IsValid();
	const FString PluginFilename = UGameFeaturesSubsystem::Get().GetPluginFilenameFromPluginURL(PluginIdentifier.GetFullPluginURL());
	IPluginManager::Get().AddToPluginsList(PluginFilename);

	// Every other GameFeaturePlugin mount in the process reaches this observer too; only an MTF companion needs any of the below.
	TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(PluginName);
	if (Plugin.IsValid() && UE::MTF::IsTestCompanionPlugin(*Plugin))
	{
		FString BlockingReason;
		if (!UE::MTF::MountRequiredPlugins(PluginName, &BlockingReason, TEXT("[MTFPluginMountObserver]")))
		{
			UE_LOGF(LogModularTest, Error, "[MTFPluginMountObserver] '%ls' dependencies are not ready before mounting: %ls", *PluginName, *BlockingReason);
		}
		else
		{
			// A background load can reach this plugin's Verse package before a later caller's timing is guaranteed, so prepare its content here, now that dependencies are ready.
			FString ContentError;
			if (!UE::MTF::PrepareTestCompanionContent(*Plugin, ContentError))
			{
				UE_LOGF(LogModularTest, Error, "[MTFPluginMountObserver] '%ls' content is not ready before mounting: %ls", *PluginName, *ContentError);
			}
		}
	}

	// Only remove the plugins-list entry if this call is what added it, so FGameFeaturePluginState_Mounting's own bAddedPluginToManager bookkeeping stays correct moments later.
	if (!bWasAlreadyKnown)
	{
		IPluginManager::Get().RemoveFromPluginsList(PluginFilename);
	}
}

// Undoes OnGameFeaturePreMounting's own content prep here, at Unloading - not at Releasing/Deactivating/Unregistering.
void UMTFPluginMountGameFeatureObserver::OnGameFeatureUnloading(const UGameFeatureData* GameFeatureData, const FString& PluginURL)
{
	const FString PluginName = UGameFeaturesSubsystem::Get().GetPluginNameFromPluginURL(PluginURL);
	TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(PluginName);
	if (Plugin.IsValid() && UE::MTF::IsTestCompanionPlugin(*Plugin))
	{
		UE::MTF::ReleaseTestCompanionContent(*Plugin);
	}
}
