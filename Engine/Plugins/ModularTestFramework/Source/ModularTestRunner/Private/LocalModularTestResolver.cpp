// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LocalModularTestResolver.h"

#include "MTFPluginMount.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/Ticker.h"
#include "Containers/VersePath.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/IPluginManager.h"
#include "ModularTestConfigRegistry.h"
#include "ModularTestLog.h"
#include "ModularTestResolverHandles.h"
#include "ModularTestRunner.h"

#if WITH_MODULAR_TEST_RUNNER

namespace LocalModularTestResolver
{

static TAutoConsoleVariable<bool> CVarDeferCompletion(
	TEXT("ModularTest.LocalResolver.DeferCompletion"),
	false,
	TEXT("When true, the local test resolver defers its OnComplete callback by one frame. Use to exercise the async resolver code paths without a real remote resolver."),
	ECVF_Default);

template <typename ResultType>
static void DeliverOrDefer(TArray<ResultType> Results, TFunction<void(TArray<ResultType>)> OnComplete)
{
	if (CVarDeferCompletion.GetValueOnGameThread())
	{
		FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateLambda(
				[OnComplete = MoveTemp(OnComplete), Results = MoveTemp(Results)](float) mutable -> bool
				{
					OnComplete(MoveTemp(Results));
					return false;
				}));
	}
	else
	{
		OnComplete(MoveTemp(Results));
	}
}

static TMap<UE::Core::FVersePath, FString> BuildPluginVersePathToNameMap()
{
	TMap<UE::Core::FVersePath, FString> PluginVersePathToNameMap;

	for (const TSharedRef<IPlugin>& Plugin : IPluginManager::Get().GetDiscoveredPlugins())
	{
		if (const FString& VersePath = Plugin->GetDescriptor().VersePath;
			!VersePath.IsEmpty())
		{
			if (UE::Core::FVersePath ParsedPath;
				UE::Core::FVersePath::TryMake(ParsedPath, VersePath) && !PluginVersePathToNameMap.Contains(ParsedPath))
			{
				PluginVersePathToNameMap.Add(MoveTemp(ParsedPath), Plugin->GetName());
			}
		}
	}

	return PluginVersePathToNameMap;
}

static FString ResolvePluginName(const FModularTestUnresolvedPluginRef& VersePathOrPluginName, const TMap<UE::Core::FVersePath, FString>& PluginVersePathToNameMap)
{
	if (UE::Core::FVersePath ParsedPath;
		UE::Core::FVersePath::TryMake(ParsedPath, FStringView(VersePathOrPluginName.ToString())))
	{
		if (const FString* FoundName = PluginVersePathToNameMap.Find(ParsedPath))
		{
			return *FoundName;
		}
		else
		{
			return {};
		}
	}
	return VersePathOrPluginName.ToString();
}

// Scoped to this batch's own targets only, never the whole registry, so it can't reintroduce a cross-plugin owner guess.
static TMap<FModularTestUnresolvedPluginRef, FString> BuildBatchOwnerByCompanion(TConstArrayView<FModularTestUnresolvedPluginRef> PluginsToResolve, const TMap<UE::Core::FVersePath, FString>& VersePathToNameMap, FModularTestConfigRegistry& Registry)
{
	TMap<FModularTestUnresolvedPluginRef, FString> BatchOwnerByCompanion;

	for (const FModularTestUnresolvedPluginRef& OtherInput : PluginsToResolve)
	{
		const FString OtherResolvedName = ResolvePluginName(OtherInput, VersePathToNameMap);
		const FModularTestConfig* OtherOwnConfig = OtherResolvedName.IsEmpty() ? nullptr : Registry.FindByParentPlugin(OtherResolvedName);
		if (!OtherOwnConfig)
		{
			continue;
		}

		for (const FModularTestConfigEntry& Entry : OtherOwnConfig->Entries)
		{
			if (Entry.TestPlugin != OtherInput)
			{
				BatchOwnerByCompanion.Add(Entry.TestPlugin, OtherResolvedName);
			}
		}
	}

	return BatchOwnerByCompanion;
}

// Own TestConfig and self-companion status combine additively, not as a priority chain, so a companion never needs a resolved "owner".
static TOptional<FModularTestResolvedConfigResult> TryOwnConfigAndSelfHit(
	const FModularTestUnresolvedPluginRef& Input,
	const FString& ResolvedName,
	FModularTestConfigRegistry& Registry,
	const TMap<FModularTestUnresolvedPluginRef, FString>& BatchOwnerByCompanion,
	const TWeakPtr<IModularTestResolver>& Resolver)
{
	const FModularTestConfig* OwnConfig = Registry.FindByParentPlugin(ResolvedName);

	TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(ResolvedName);
	const bool bLooksLikeCompanion = Plugin.IsValid() && FModularTestRunner::IsTestCompanionPlugin(*Plugin);

	if (!OwnConfig && !bLooksLikeCompanion)
	{
		UE::MTF::RecordCompanionSkipReason(Input.ToString(), TEXT("has no TestConfig and is not a test companion plugin"));
		return {};
	}

	const FString* OwningParent = BatchOwnerByCompanion.Find(Input);

	// Batch ownership only ever suppresses a redundant SELF-HIT - it must never suppress this input's
	// own TestConfig, which is the only place ITS OWN referenced companions (and its own Suites/TagFilter) live.
	if (!OwnConfig && OwningParent)
	{
		UE_LOGF(LogModularTest, Display, "[LocalModularTestResolver] '%ls' (as '%ls') already covered by '%ls' in this same run - not mounting a second self entry.", *Input.ToString(), *ResolvedName, **OwningParent);

		// Attributed to the owner, not returned unresolved - an empty {} here reads upstream as "no resolver handled this" and logs a spurious warning.
		return FModularTestResolvedConfigResult{ Input, MakeValue(MakeShared<FBasicModularTestResolvedConfigHandle>(ResolvedName, *OwningParent, FModularTestConfig{}, Resolver)) };
	}

	FModularTestConfig Result;

	if (OwnConfig)
	{
		UE_LOGF(LogModularTest, Display, "[LocalModularTestResolver] Found TestConfig for '%ls' (as '%ls') (%d entries).", *Input.ToString(), *ResolvedName, OwnConfig->Entries.Num());
		Result = *OwnConfig;
	}
	else
	{
		Result.SourceLabel = FString::Printf(TEXT("<self:%ls>"), *Input.ToString());
	}

	// A batch owner already covers scanning this plugin's own module for tests, so adding a self entry here too would register them twice.
	if (bLooksLikeCompanion && !OwningParent && !Result.FindMatchingEntry(Input))
	{
		UE_LOGF(LogModularTest, Display, "[LocalModularTestResolver] '%ls' (as '%ls') is itself a test companion - mounting it and running its own tests.", *Input.ToString(), *ResolvedName);

		FModularTestConfigEntry SelfEntry;
		SelfEntry.TestPlugin = Input;
		Result.Entries.Add(MoveTemp(SelfEntry));
	}

	return FModularTestResolvedConfigResult{ Input, MakeValue(MakeShared<FBasicModularTestResolvedConfigHandle>(ResolvedName, ResolvedName, MoveTemp(Result), Resolver)) };
}

} // namespace LocalModularTestResolver

void FLocalModularTestResolver::ResolvePluginTestConfigs(TConstArrayView<FModularTestUnresolvedPluginRef> PluginsToResolve, TFunction<void(TArray<FModularTestResolvedConfigResult>)> OnComplete, TFunction<bool()> IsCancelled, const TOptional<EModularTestResolutionPreference>& ResolutionPreference)
{
	if (PluginsToResolve.IsEmpty())
	{
		LocalModularTestResolver::DeliverOrDefer<FModularTestResolvedConfigResult>({}, MoveTemp(OnComplete));
		return;
	}

	FModularTestConfigRegistry& Registry = FModularTestConfigRegistry::Get();
	Registry.EnsureBuilt();

	TMap<UE::Core::FVersePath, FString> VersePathToNameMap = LocalModularTestResolver::BuildPluginVersePathToNameMap();
	const TWeakPtr<IModularTestResolver> WeakSelf = AsShared();

	// Precomputed once so ownership of a shared companion doesn't depend on loop order below.
	const TMap<FModularTestUnresolvedPluginRef, FString> BatchOwnerByCompanion = LocalModularTestResolver::BuildBatchOwnerByCompanion(PluginsToResolve, VersePathToNameMap, Registry);

	TArray<FModularTestResolvedConfigResult> Results;
	Results.Reserve(PluginsToResolve.Num());

	for (const FModularTestUnresolvedPluginRef& Input : PluginsToResolve)
	{
		const FString ResolvedName = LocalModularTestResolver::ResolvePluginName(Input, VersePathToNameMap);
		if (ResolvedName.IsEmpty())
		{
			UE::MTF::RecordCompanionSkipReason(Input.ToString(), TEXT("does not resolve to a plugin name in this process"));
			continue;
		}

		if (TOptional<FModularTestResolvedConfigResult> Result = LocalModularTestResolver::TryOwnConfigAndSelfHit(Input, ResolvedName, Registry, BatchOwnerByCompanion, WeakSelf))
		{
			Results.Add(MoveTemp(Result.GetValue()));
		}
	}

	LocalModularTestResolver::DeliverOrDefer(MoveTemp(Results), MoveTemp(OnComplete));
}

void FLocalModularTestResolver::ResolvePlugins(TConstArrayView<FModularTestUnresolvedPluginRef> PluginsToResolve, TFunction<void(TArray<FModularTestResolvedPluginResult>)> OnComplete, TFunction<bool()> IsCancelled, const TOptional<EModularTestResolutionPreference>& ResolutionPreference)
{
	if (PluginsToResolve.IsEmpty())
	{
		LocalModularTestResolver::DeliverOrDefer<FModularTestResolvedPluginResult>({}, MoveTemp(OnComplete));
		return;
	}

	IPluginManager& PM = IPluginManager::Get();
	TMap<UE::Core::FVersePath, FString> PluginVersePathToNameMap = LocalModularTestResolver::BuildPluginVersePathToNameMap();
	const TWeakPtr<IModularTestResolver> WeakSelf = AsShared();

	TArray<FModularTestResolvedPluginResult> Results;
	Results.Reserve(PluginsToResolve.Num());

	for (const FModularTestUnresolvedPluginRef& PluginToResolve : PluginsToResolve)
	{
		FString ResolvedPluginName = LocalModularTestResolver::ResolvePluginName(PluginToResolve, PluginVersePathToNameMap);
		if (ResolvedPluginName.IsEmpty())
		{
			UE::MTF::RecordCompanionSkipReason(PluginToResolve.ToString(), TEXT("does not resolve to a plugin name in this process"));
			continue;
		}

		TSharedPtr<IPlugin> Plugin = PM.FindPlugin(ResolvedPluginName);
		if (!Plugin.IsValid())
		{
			UE::MTF::RecordCompanionSkipReason(PluginToResolve.ToString(), TEXT("does not match any plugin discovered by this host"));
			continue;
		}

		ensureMsgf(Plugin->GetDescriptor().bExplicitlyLoaded,
			TEXT("TestCompanion '%s' is missing ExplicitlyLoaded=true in its .uplugin. ")
			TEXT("Test companions MUST be ExplicitlyLoaded so they are only loaded when the test runner mounts them."),
			*ResolvedPluginName);

		if (Plugin->IsEnabled() && Plugin->IsMounted())
		{
			UE_LOGF(LogModularTest, Verbose, "[ModularTestRunner] TestCompanion '%ls' (as '%ls') already enabled.", *PluginToResolve.ToString(), *ResolvedPluginName);
		}
		else
		{
			FString MissingModule;
			if (!UE::MTF::AreRequiredModulesAvailable(ResolvedPluginName, &MissingModule))
			{
				UE_LOGF(LogModularTest, Display, "[LocalModularTestResolver] Skipping TestCompanion '%ls' (as '%ls'): module '%ls' is not built into this binary.", *PluginToResolve.ToString(), *ResolvedPluginName, *MissingModule);
				UE::MTF::RecordCompanionSkipReason(PluginToResolve.ToString(), FString::Printf(TEXT("module '%s' is not built into this binary"), *MissingModule));
				continue;
			}

			FString BlockingReason;
			if (!UE::MTF::MountRequiredPlugins(ResolvedPluginName, &BlockingReason, TEXT("[LocalModularTestResolver]")))
			{
				UE_LOGF(LogModularTest, Display, "[LocalModularTestResolver] Skipping TestCompanion '%ls' (as '%ls'): %ls.", *PluginToResolve.ToString(), *ResolvedPluginName, *BlockingReason);
				UE::MTF::RecordCompanionSkipReason(PluginToResolve.ToString(), BlockingReason);
				continue;
			}

			if (!PM.MountExplicitlyLoadedPlugin(ResolvedPluginName))
			{
				UE_LOGF(LogModularTest, Display, "[LocalModularTestResolver] Skipping TestCompanion '%ls' (as '%ls'): the plugin manager refused the mount.", *PluginToResolve.ToString(), *ResolvedPluginName);
				UE::MTF::RecordCompanionSkipReason(PluginToResolve.ToString(), TEXT("the plugin manager refused the mount"));
				continue;
			}

			Plugin = PM.FindPlugin(ResolvedPluginName);
			if (!Plugin.IsValid() || !Plugin->IsEnabled())
			{
				UE_LOGF(LogModularTest, Display, "[LocalModularTestResolver] Skipping TestCompanion '%ls' (as '%ls'): not enabled after mount.", *PluginToResolve.ToString(), *ResolvedPluginName);
				UE::MTF::RecordCompanionSkipReason(PluginToResolve.ToString(), TEXT("not enabled after mount"));
				continue;
			}
		}

		// The mount reports success even when a module fails to load; an earlier mount can be in the same state.
		FString UnloadedModule;
		if (!UE::MTF::AreMountedModulesLoaded(ResolvedPluginName, &UnloadedModule))
		{
			UE_LOGF(LogModularTest, Display, "[LocalModularTestResolver] Skipping TestCompanion '%ls' (as '%ls'): module '%ls' never loaded.", *PluginToResolve.ToString(), *ResolvedPluginName, *UnloadedModule);
			UE::MTF::RecordCompanionSkipReason(PluginToResolve.ToString(), FString::Printf(TEXT("module '%s' never loaded"), *UnloadedModule));
			continue;
		}

		Results.Add({ PluginToResolve, MakeValue(MakeShared<FBasicModularTestResolvedPluginHandle>(MoveTemp(ResolvedPluginName), WeakSelf)) });
	}

	LocalModularTestResolver::DeliverOrDefer(MoveTemp(Results), MoveTemp(OnComplete));
}

void FLocalModularTestResolver::UnloadPlugins(TConstArrayView<TSharedRef<IModularTestResolvedPluginHandle>> PluginsToUnload, TFunction<void(TArray<FModularTestUnloadPluginResult>)> OnComplete)
{
	if (PluginsToUnload.IsEmpty())
	{
		LocalModularTestResolver::DeliverOrDefer<FModularTestUnloadPluginResult>({}, MoveTemp(OnComplete));
		return;
	}

	IPluginManager& PM = IPluginManager::Get();

	TArray<FModularTestUnloadPluginResult> Results;
	Results.Reserve(PluginsToUnload.Num());

	for (const TSharedRef<IModularTestResolvedPluginHandle>& PluginToUnload : PluginsToUnload)
	{
		if (PluginToUnload->GetResolver().Get() != this)
		{
			continue;
		}

		const FString& ResolvedName = PluginToUnload->GetResolvedName();

		if (TSharedPtr<IPlugin> Plugin = PM.FindPlugin(ResolvedName);
			!Plugin || !Plugin->IsMounted())
		{
			// If we get here then the plugin was already unloaded or removed, so just mark the unload as a success
			Results.Add({ PluginToUnload, MakeValue(PluginToUnload->GetResolvedName()) });
			continue;
		}

		FText FailReason;
		if (PM.UnmountExplicitlyLoadedPlugin(ResolvedName, &FailReason, /*bAllowUnloadCode=*/false))
		{
			Results.Add({ PluginToUnload, MakeValue(ResolvedName) });
		}
		else
		{
			Results.Add({ PluginToUnload, MakeError(MoveTemp(FailReason)) });
		}
	}

	LocalModularTestResolver::DeliverOrDefer(MoveTemp(Results), MoveTemp(OnComplete));
}

#endif // WITH_MODULAR_TEST_RUNNER
