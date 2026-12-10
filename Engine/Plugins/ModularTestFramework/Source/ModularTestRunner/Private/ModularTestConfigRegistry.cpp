// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestConfigRegistry.h"

#if WITH_MODULAR_TEST_RUNNER

#include "ModularTestLog.h"
#include "HAL/ThreadHeartBeat.h"
#include "Interfaces/IPluginManager.h"
#include "Modules/ModuleManager.h"

namespace ModularTestDiscovery::Private
{
	TOptional<FModularTestConfig> ParseTestConfigFromPlugin(const FString& PluginName);
}

FModularTestConfigRegistry& FModularTestConfigRegistry::Get()
{
	static FModularTestConfigRegistry Instance;
	return Instance;
}

FModularTestConfigRegistry::~FModularTestConfigRegistry()
{
	UnhookPluginManager();
}

void FModularTestConfigRegistry::EnsureBuilt()
{
	check(IsInGameThread());

	if (bBuilt || bBuilding)
	{
		return;
	}

	// Building disk-reads + JSON-parses every discovered plugin descriptor; on a cooked client that is a multi-hundred-ms game-thread stall, and registry setup is not frame-paced.
	FSlowHeartBeatScope SuspendHeartBeat;
	FDisableHitchDetectorScope SuspendGameThreadHitch;

	bool bConsumedDeferredInvalidation = false;

	do
	{
		bInvalidateRequested = false;
		bBuilding = true;
		HookPluginManager();
		RebuildIndexes();
		bBuilding = false;

		bConsumedDeferredInvalidation |= bInvalidateRequested;
	}
	while (bInvalidateRequested);

	bBuilt = true;

	int32 TotalEntries = 0;
	for (const TPair<FString, FModularTestConfig>& Pair : ByParent)
	{
		TotalEntries += Pair.Value.Entries.Num();
	}

	UE_LOGF(LogModularTest, Display, "[ModularTestConfig] Loaded %d config(s), %d entries.", ByParent.Num(), TotalEntries);

	// A mid-build invalidation refreshes the data via the extra rebuild pass but deliberately does not notify: broadcasting from here would run listeners inside callers holding live pointers into ByParent, and the only way to invalidate mid-build is re-entering from RebuildIndexes, which parses descriptors without pumping and so never observes an external mount.
	if (bConsumedDeferredInvalidation)
	{
		UE_LOGF(LogModularTest, Verbose, "[ModularTestConfig] Deferred invalidation consumed by rebuild.");
	}
}

FModularTestConfigRegistry::FOnConfigsInvalidated& FModularTestConfigRegistry::OnConfigsInvalidated()
{
	return OnConfigsInvalidatedEvent;
}

void FModularTestConfigRegistry::Invalidate()
{
	check(IsInGameThread());

	if (bBuilding)
	{
		bInvalidateRequested = true;
		return;
	}

	bBuilt = false;
	ByParent.Reset();

	OnConfigsInvalidatedEvent.Broadcast();
}

void FModularTestConfigRegistry::RebuildIndexes()
{
	ByParent.Reset();

	for (const TSharedRef<IPlugin>& Plugin : IPluginManager::Get().GetDiscoveredPlugins())
	{
		TOptional<FModularTestConfig> ConfigOpt = ModularTestDiscovery::Private::ParseTestConfigFromPlugin(Plugin->GetName());
		if (!ConfigOpt.IsSet())
		{
			continue;
		}

		ByParent.Add(Plugin->GetName(), MoveTemp(ConfigOpt.GetValue()));
	}
}

void FModularTestConfigRegistry::HookPluginManager()
{
	if (bPluginHooksActive)
	{
		return;
	}

	IPluginManager& PluginManager = IPluginManager::Get();
	PluginManager.OnNewPluginCreated().AddRaw(this, &FModularTestConfigRegistry::OnPluginEvent);
	PluginManager.OnPluginEdited().AddRaw(this, &FModularTestConfigRegistry::OnPluginEvent);

	// A plugin mounted after startup fires neither of the above; game feature mounts only broadcast this one.
	PluginManager.OnNewPluginMounted().AddRaw(this, &FModularTestConfigRegistry::OnPluginEvent);

	bPluginHooksActive = true;
}

void FModularTestConfigRegistry::UnhookPluginManager()
{
	if (!bPluginHooksActive)
	{
		return;
	}

	if (!FModuleManager::Get().IsModuleLoaded(TEXT("Projects")))
	{
		bPluginHooksActive = false;
		return;
	}

	IPluginManager& PluginManager = IPluginManager::Get();
	PluginManager.OnNewPluginCreated().RemoveAll(this);
	PluginManager.OnPluginEdited().RemoveAll(this);
	PluginManager.OnNewPluginMounted().RemoveAll(this);

	bPluginHooksActive = false;
}

void FModularTestConfigRegistry::OnPluginEvent(IPlugin& Plugin)
{
	const FString& PluginName = Plugin.GetName();

	// Parsing this one descriptor keeps unrelated plugin mounts from forcing a full-registry reparse; the cheaper cached-json field probe is editor-only.
	if (!ByParent.Contains(PluginName) && !ModularTestDiscovery::Private::ParseTestConfigFromPlugin(PluginName).IsSet())
	{
		return;
	}

	Invalidate();
}

const FModularTestConfig* FModularTestConfigRegistry::FindByParentPlugin(const FString& ParentName)
{
	EnsureBuilt();
	return ByParent.Find(ParentName);
}

const TMap<FString, FModularTestConfig>& FModularTestConfigRegistry::AllByParent()
{
	EnsureBuilt();
	return ByParent;
}

#endif // WITH_MODULAR_TEST_RUNNER
