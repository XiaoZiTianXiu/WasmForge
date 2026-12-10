// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestRunner.h"

#if WITH_MODULAR_TEST_RUNNER

#include "ModularTestLog.h"
#include "ModularTestConfigRegistry.h"
#include "ModularTestDiscovery.h"
#include "ModularTestRegistry.h"
#include "ModularTest.h"
#include "MTFPluginMount.h"
#include "MTFResolutionPreference.h"
#include "MTFResolverWaterfall.h"
#include "IModularTestDiscoveryProvider.h"
#include "IModularTestResolver.h"
#include "Interfaces/IPluginManager.h"
#include "Features/IModularFeatures.h"

const FName IModularTestDiscoveryProvider::FeatureName(TEXT("ModularTestDiscoveryProvider"));

TArray<IModularTestDiscoveryProvider*> FModularTestRunner::GetDiscoveryProviders()
{
	return IModularFeatures::Get().GetModularFeatureImplementations<IModularTestDiscoveryProvider>(
		IModularTestDiscoveryProvider::FeatureName);
}

void FModularTestRunner::NotifyDiscoveryProvidersOfMountedCompanions(const TArray<FString>& MountedTestCompanionNames, TFunction<void()> OnAllProvidersComplete)
{
	TArray<IModularTestDiscoveryProvider*> Providers = GetDiscoveryProviders();

	if (Providers.IsEmpty())
	{
		OnAllProvidersComplete();
		return;
	}

	TSharedRef<int32> PendingProviderCount = MakeShared<int32>(Providers.Num());

	for (IModularTestDiscoveryProvider* Provider : Providers)
	{
		Provider->OnTestCompanionsMounted(MountedTestCompanionNames, [PendingProviderCount, OnAllProvidersComplete]() mutable
		{
			checkf(*PendingProviderCount > 0, TEXT("IModularTestDiscoveryProvider called OnComplete more than once for the same OnTestCompanionsMounted invocation"));

			if (--(*PendingProviderCount) == 0)
			{
				OnAllProvidersComplete();
			}
		});
	}
}

void FModularTestRunner::DiscoverTestCompanions(const FModularTestRunParams& Params, TFunction<void(TMap<FString, FModularTestConfig>)> OnComplete, TFunction<bool()> IsCancelled, TArray<FString>* OutParentsInCallerOrder)
{
	if (Params.PluginNames.IsEmpty() && Params.bRunAll)
	{
		TMap<FString, FModularTestConfig> Result = FModularTestConfigRegistry::Get().AllByParent();
		UE_LOGF(LogModularTest, Display, "[ModularTestRunner] RunAll - %d plugin(s) with TestConfig.", Result.Num());

		// A bulk sweep has no caller order to honour, so registry order is the claim order; stated here rather than left empty.
		if (OutParentsInCallerOrder)
		{
			Result.GetKeys(*OutParentsInCallerOrder);
		}
		if (Result.IsEmpty())
		{
			UE_LOGF(LogModularTest, Warning, "[ModularTestRunner] No plugins with TestConfig matched the request.");
		}
		OnComplete(MoveTemp(Result));
		return;
	}

	if (Params.PluginNames.IsEmpty())
	{
		UE_LOGF(LogModularTest, Warning, "[ModularTestRunner] No plugins with TestConfig matched the request.");
		OnComplete({});
		return;
	}

	// Capture inputs needed in the waterfall callback
	TArray<FModularTestUnresolvedPluginRef> RequestedPluginNames = Params.PluginNames;
	FModularTestConfig RequestedScope = Params.RequestedScope;
	const TFunction<bool()> IsCancelledForCompletion = IsCancelled;

	UE::MTF::Private::RunResolvePluginTestConfigsWaterfall(
		Params.PluginNames,
		[RequestedPluginNames = MoveTemp(RequestedPluginNames), RequestedScope = MoveTemp(RequestedScope), OutParentsInCallerOrder, OnComplete = MoveTemp(OnComplete), IsCancelledForCompletion](TArray<FModularTestResolvedConfigResult> ConfigResults) mutable
		{
			// A superseded run's own deferred resolver completion must not record into the run that replaced it.
			const bool bStaleRun = IsCancelledForCompletion && IsCancelledForCompletion();

			TMap<FString, FModularTestConfig> Result;

			// The waterfall answers grouped by resolver, so its order is not the caller's. Parent order decides which
			// claimant gets first pick of a shared companion, so rebuild the caller's order before recording anything.
			TArray<int32> OrderedResultIndices;
			OrderedResultIndices.Reserve(ConfigResults.Num());

			for (const FModularTestUnresolvedPluginRef& Requested : RequestedPluginNames)
			{
				const int32 FoundIndex = ConfigResults.IndexOfByPredicate([&Requested](const FModularTestResolvedConfigResult& Candidate) { return Candidate.UnresolvedName == Requested; });

				if (FoundIndex != INDEX_NONE)
				{
					OrderedResultIndices.AddUnique(FoundIndex);
				}
			}

			// A resolver can answer for a ref the caller never named; appending keeps it rather than dropping it.
			for (int32 ResultIndex = 0; ResultIndex < ConfigResults.Num(); ++ResultIndex)
			{
				OrderedResultIndices.AddUnique(ResultIndex);
			}

			for (int32 ResultIndex : OrderedResultIndices)
			{
				FModularTestResolvedConfigResult& ConfigResult = ConfigResults[ResultIndex];

				if (!ConfigResult.HandleOrError.HasValue())
				{
					const FString Reason = ConfigResult.HandleOrError.GetError().ToString();
					UE_LOGF(LogModularTest, Error, "[ModularTestRunner] Resolver returned error for '%ls': %ls",
						*ConfigResult.UnresolvedName.ToString(), *Reason);
					if (!bStaleRun)
					{
						UE::MTF::RecordCompanionFailureReason(ConfigResult.UnresolvedName.ToString(), Reason);
					}
					continue;
				}

				const IModularTestResolvedConfigHandle& Handle = *ConfigResult.HandleOrError.GetValue();
				const FModularTestConfig& Config = Handle.GetTestConfig();

				// The caller's scope is keyed by the ref it named, not by the parent that ref resolved to. A caller can
				// name one ref several times to ask for different slices of it, so every matching scope is applied.
				TArray<const FModularTestConfigEntry*> ScopeEntries = RequestedScope.FindMatchingEntries(ConfigResult.UnresolvedName);

				if (ScopeEntries.IsEmpty())
				{
					ScopeEntries.Add(nullptr);
				}

				// Applying several slices appends the parent's entries once per slice. Where the parent declares a
				// "Then" that would leave both ends of the edge repeated, which is the layout the parser refuses: the
				// edge is keyed on the companion, and sort priority is fixed at its first visit. Keep the first slice.
				const bool bParentHasPrerequisite = Config.Entries.ContainsByPredicate(
					[](const FModularTestConfigEntry& Entry) { return !Entry.DependsOnCompanion.IsEmpty(); });

				if (bParentHasPrerequisite && ScopeEntries.Num() > 1)
				{
					UE_LOGF(LogModularTest, Warning, "[ModularTestRunner] '%ls' is named %d times but '%ls' declares a \"Then\", which cannot be sliced; only the first scope is applied.", *ConfigResult.UnresolvedName.ToString(), ScopeEntries.Num(), *Handle.GetParentName());
					ScopeEntries.SetNum(1);
				}

				TArray<FString> UnhonouredScopeReasons;
				int32 SlicesThatSelectedNothing = 0;

				for (const FModularTestConfigEntry* ScopeEntry : ScopeEntries)
				{
					const int32 ReasonsBefore = UnhonouredScopeReasons.Num();
					FModularTestRunner::AddScopedConfigForParent(Result, Handle.GetParentName(), ScopeEntry, Config, &UnhonouredScopeReasons);

					if (UnhonouredScopeReasons.Num() > ReasonsBefore)
					{
						++SlicesThatSelectedNothing;
					}
				}

				// One slice of a ref selecting nothing is ordinary - a sibling slice took those tests, or its filter
				// matched none - so it must not fail the run. It still says so, because the same shape is what a
				// mistyped suite or tag looks like, and dropping it silently is how that goes unnoticed.
				if (SlicesThatSelectedNothing > 0 && SlicesThatSelectedNothing < ScopeEntries.Num())
				{
					for (const FString& Reason : UnhonouredScopeReasons)
					{
						UE_LOGF(LogModularTest, Display, "[ModularTestRunner] '%ls': %ls. Another slice of it selected tests, so the run is unaffected.", *ConfigResult.UnresolvedName.ToString(), *Reason);
					}

					UnhonouredScopeReasons.Reset();
				}

				if (!bStaleRun && !UnhonouredScopeReasons.IsEmpty())
				{
					UE::MTF::RecordCompanionFailureReason(ConfigResult.UnresolvedName.ToString(), FString::Join(UnhonouredScopeReasons, TEXT("; ")));
				}

				// Recorded here because only this loop knows which ref asked for which parent; the returned map cannot say.
				if (OutParentsInCallerOrder && Result.Contains(Handle.GetParentName()))
				{
					OutParentsInCallerOrder->AddUnique(Handle.GetParentName());
				}
			}

			for (const FModularTestUnresolvedPluginRef& Unresolved : RequestedPluginNames)
			{
				const bool bResolved = ConfigResults.ContainsByPredicate([&Unresolved](const FModularTestResolvedConfigResult& R) { return R.UnresolvedName == Unresolved; });
				if (bResolved)
				{
					continue;
				}

				// A resolver that drops a candidate without returning a result leaves no error to print; the recorded reason is the only account of why.
				FString SkipReason;
				if (UE::MTF::FindCompanionSkipReason(Unresolved.ToString(), SkipReason))
				{
					UE_LOGF(LogModularTest, Warning, "[ModularTestRunner] No TestConfig found for '%ls': %ls", *Unresolved.ToString(), *SkipReason);
				}
				else
				{
					const FString Reason = TEXT("no resolver returned a result for it");
					UE_LOGF(LogModularTest, Warning, "[ModularTestRunner] No TestConfig found for '%ls': %ls.", *Unresolved.ToString(), *Reason);

					// This is a generic catch-all, not resolver-authored text - never let it clobber an earlier, more specific reason for the same ref.
					FString ExistingReason;
					if (!bStaleRun && !UE::MTF::FindCompanionFailureReason(Unresolved.ToString(), ExistingReason))
					{
						UE::MTF::RecordCompanionFailureReason(Unresolved.ToString(), Reason);
					}
				}
			}

			if (Result.IsEmpty())
			{
				UE_LOGF(LogModularTest, Warning, "[ModularTestRunner] No plugins with TestConfig matched the request.");
			}

			OnComplete(MoveTemp(Result));
		},
		MoveTemp(IsCancelled),
		UE::MTF::GetRequestedResolutionPreference());
}

void FModularTestRunner::LoadTestCompanions(const TArray<FModularTestUnresolvedPluginRef>& TestCompanionNames, FModularTestResolvedNameCache& InOutResolvedNameCache, TFunction<void(TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>)> OnComplete, TFunction<bool()> IsCancelled)
{
	UE::MTF::MountTestCompanions(
		TestCompanionNames,
		[&InOutResolvedNameCache, OnComplete = MoveTemp(OnComplete)](TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>> LoadedCompanions) mutable
		{
			for (const TPair<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>& Pair : LoadedCompanions)
			{
				InOutResolvedNameCache.AddResolvedName(Pair.Key, Pair.Value->GetResolvedName());
			}
			if (LoadedCompanions.Num() > 0)
			{
				// We may have installed new plugins, so need to invalidate the config registry here (as IPluginManager doesn't have a hook for this)
				FModularTestConfigRegistry::Get().Invalidate();
			}
			OnComplete(MoveTemp(LoadedCompanions));
		},
		MoveTemp(IsCancelled),
		TEXT("[ModularTestRunner]"));
}

void FModularTestRunner::RunDeferredDiscovery(const TMultiMap<FString, FString>& PluginToTestCompanion)
{
	TArray<UClass*> AllTestClasses;
	GetDerivedClasses(UModularTest::StaticClass(), AllTestClasses, true);

	TArray<FString> UniqueCompanionNames;
	for (const TPair<FString, FString>& Pair : PluginToTestCompanion)
	{
		UniqueCompanionNames.AddUnique(Pair.Value);
	}

	FModularTestContentDiscoveryBatch ContentBatch;
	FModularTestDiscovery::BuildContentDiscoveryBatch(UniqueCompanionNames, ContentBatch);

	TArray<IModularTestDiscoveryProvider*> Providers = GetDiscoveryProviders();

	for (const TPair<FString, FString>& Pair : PluginToTestCompanion)
	{
		const FString& PluginUnderTest = Pair.Key;
		const FString& TestCompanionName = Pair.Value;

		FModularTestDiscovery::DiscoverCppTests(TestCompanionName, PluginUnderTest, AllTestClasses);
		FModularTestDiscovery::DiscoverBlueprintTests(TestCompanionName, PluginUnderTest, ContentBatch);
		FModularTestDiscovery::DiscoverPythonTests(TestCompanionName, PluginUnderTest);

		for (IModularTestDiscoveryProvider* Provider : Providers)
		{
			Provider->DiscoverTests(TestCompanionName, PluginUnderTest);
		}
	}
}

namespace UE::MTF::Private
{

using FLoadTestCompanionsFn = TFunction<void(const TArray<FModularTestUnresolvedPluginRef>&, FModularTestResolvedNameCache&, TFunction<void(TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>)>)>;
using FRunDeferredDiscoveryFn = TFunction<void(const TMultiMap<FString, FString>&)>;

// Context for the sequential per-dep loading loop in ExpandWithDependencies.
// The TFunction operation members are set by ExpandWithDependencies (a member of FModularTestRunner)
// to bridge access to private methods from the free-function ProcessNextDep below.
struct FExpandWithDepsContext
{
	// Pointers into caller-owned data. Caller must keep alive (via shared state capture) until OnComplete fires.
	TArray<FString>* InOutPluginNames;
	TMultiMap<FString, FString>* InOutPluginToTestCompanion;
	FModularTestResolvedNameCache* InOutResolvedNameCache;
	TMap<FString, FModularTestConfig>* InOutDepConfigs;
	FModularTestCompanionOwners* InOutOwnerByCompanion;
	TMap<FString, TSet<FString>>* OutPluginDeps;
	TFunction<void()> OnComplete;
	TFunction<bool()> IsCancelled;

	TArray<FString> DepQueue;
	TSet<FString> AllDeps;

	// Bound to private FModularTestRunner methods by ExpandWithDependencies.
	FLoadTestCompanionsFn LoadTestCompanions;
	FRunDeferredDiscoveryFn RunDeferredDiscovery;
};

static void ProcessNextDep(TSharedRef<FExpandWithDepsContext> Ctx)
{
	// Find next dep in the queue that has a TestConfig.
	while (!Ctx->DepQueue.IsEmpty())
	{
		const FString DepName = Ctx->DepQueue.Pop(EAllowShrinking::No);

		// TODO: This is processing raw plugin names, but we need to verify it works correctly for remotely resolved plugin dependencies too
		//       (it should, as they will be installed alongside the main plugin, and should be known to IPluginManager by this point).
		TOptional<FModularTestConfig> Config = FModularTestDiscovery::FindTestConfigFor(DepName);
		if (!Config.IsSet())
		{
			continue;
		}

		TArray<FModularTestUnresolvedPluginRef> AllTestCompanionsForDep;
		AllTestCompanionsForDep.Reserve(Config->Entries.Num());
		for (const FModularTestConfigEntry& Entry : Config->Entries)
		{
			AllTestCompanionsForDep.Add(Entry.TestPlugin);
		}

		UE_LOGF(LogModularTest, Display, "[TestDependencies] Found TestConfig for dependency '%ls' (%d entries).", *DepName, Config->Entries.Num());

		Ctx->LoadTestCompanions(AllTestCompanionsForDep, *Ctx->InOutResolvedNameCache,
			[Ctx, DepName, Config = MoveTemp(Config)](TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>> LoadedCompanions) mutable
			{
				if (Ctx->IsCancelled && Ctx->IsCancelled())
				{
					return;
				}

				if (LoadedCompanions.IsEmpty())
				{
					UE_LOGF(LogModularTest, Warning, "[TestDependencies] Failed to load any TestCompanion for dependency '%ls' - skipping.", *DepName);
					ProcessNextDep(Ctx);
					return;
				}

				UE::MTF::AddActiveTestCompanionPlugins(LoadedCompanions);

				const TArray<FString> LoadedCompanionResolvedNames = UE::MTF::GetResolvedPluginNames(LoadedCompanions);

				TMap<FModularTestUnresolvedPluginRef, FString> LoadedCompanionNames;
				LoadedCompanionNames.Reserve(LoadedCompanions.Num());
				for (const TPair<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>& LoadedCompanion : LoadedCompanions)
				{
					LoadedCompanionNames.Add(LoadedCompanion.Key, LoadedCompanion.Value->GetResolvedName());
				}

				auto ContinueAfterCompanionsMounted = [Ctx, DepName, Config = MoveTemp(Config), LoadedCompanionNames = MoveTemp(LoadedCompanionNames)]() mutable
				{
					if (Ctx->IsCancelled && Ctx->IsCancelled())
					{
						return;
					}

					Ctx->InOutDepConfigs->Add(DepName, MoveTemp(Config.GetValue()));

					// An unconstrained dependency claim widens an owner the user scoped explicitly; this over-runs, never under-runs.
					FModularTestRunner::MergeSharedCompanionClaims(*Ctx->InOutDepConfigs, MakeArrayView(&DepName, 1), LoadedCompanionNames, *Ctx->InOutOwnerByCompanion);

					// Scoped to this dependency so only its own claims yield pairs; a seed owner keeps the companion.
					TMap<FString, FModularTestConfig> DepOnlyConfigs;
					DepOnlyConfigs.Add(DepName, Ctx->InOutDepConfigs->FindChecked(DepName));

					TArray<FString> DepDiscoveryParents;
					const TMultiMap<FString, FString> DepMap = FModularTestRunner::BuildDiscoveryPairs(DepOnlyConfigs, LoadedCompanionNames, *Ctx->InOutOwnerByCompanion, DepDiscoveryParents);

					for (const TPair<FString, FString>& DepPair : DepMap)
					{
						Ctx->InOutPluginToTestCompanion->Add(DepPair.Key, DepPair.Value);
					}

					// Keeps a dependency whose every claim was gated out, which still holds those companions against unmount.
					for (const FString& DepDiscoveryParent : DepDiscoveryParents)
					{
						Ctx->InOutPluginNames->AddUnique(DepDiscoveryParent);
					}

					Ctx->RunDeferredDiscovery(DepMap);

					ProcessNextDep(Ctx);
				};

				FModularTestRunner::NotifyDiscoveryProvidersOfMountedCompanions(LoadedCompanionResolvedNames, MoveTemp(ContinueAfterCompanionsMounted));
			});

		// LoadTestCompanions will call back (sync or async) — return here and let it drive.
		return;
	}

	// Queue exhausted — topo sort and complete.
	TArray<FString> SortedDeps = Ctx->AllDeps.Array();
	UE::MTF::TopoSortPlugins(SortedDeps, Ctx->AllDeps, Ctx->OutPluginDeps);

	// A parent whose every claim was gated out owns no companion here, but still holds them against unmount.
	const TArray<FString> PreservedNames = *Ctx->InOutPluginNames;

	Ctx->InOutPluginNames->Reset();
	for (const FString& Dep : SortedDeps)
	{
		if (Ctx->InOutPluginToTestCompanion->Contains(Dep) || PreservedNames.Contains(Dep))
		{
			Ctx->InOutPluginNames->Add(Dep);
		}
	}

	UE_LOGF(LogModularTest, Display, "[TestDependencies] Expanded to %d plugins (leaf-first)", Ctx->InOutPluginNames->Num());
	for (int32 Index = 0; Index < Ctx->InOutPluginNames->Num(); ++Index)
	{
		UE_LOGF(LogModularTest, Verbose, "[TestDependencies]   [%d] %ls", Index, *(*Ctx->InOutPluginNames)[Index]);
	}

	Ctx->OnComplete();
}

} // namespace UE::MTF::Private

void FModularTestRunner::ExpandWithDependencies(TArray<FString>& InOutPluginNames, TMultiMap<FString, FString>& InOutPluginToTestCompanion, FModularTestResolvedNameCache& InOutResolvedNameCache, TMap<FString, FModularTestConfig>& InOutDepConfigs, FModularTestCompanionOwners& InOutOwnerByCompanion, TMap<FString, TSet<FString>>* OutPluginDeps, TFunction<void()> OnComplete, TFunction<bool()> IsCancelled)
{
	IPluginManager& PluginManager = IPluginManager::Get();
	const TArray<FString> OriginalNames = InOutPluginNames;

	TSet<FString> AllDeps;
	TArray<FString> Stack = OriginalNames;

	while (Stack.Num() > 0)
	{
		FString Current = Stack.Pop();
		bool bAlreadyIn = false;
		AllDeps.Add(Current, &bAlreadyIn);
		if (bAlreadyIn)
		{
			continue;
		}

		TSharedPtr<IPlugin> Plugin = PluginManager.FindPlugin(Current);
		if (!Plugin.IsValid())
		{
			continue;
		}

		for (const FPluginReferenceDescriptor& DepRef : Plugin->GetDescriptor().Plugins)
		{
			if (DepRef.bEnabled)
			{
				Stack.Add(DepRef.Name);
			}
		}
	}

	// Build queue of non-original deps to load (order follows TSet iteration).
	TArray<FString> DepQueue;
	for (const FString& DepName : AllDeps)
	{
		if (!OriginalNames.Contains(DepName))
		{
			DepQueue.Add(DepName);
		}
	}

	if (DepQueue.IsEmpty())
	{
		TArray<FString> SortedDeps = AllDeps.Array();
		UE::MTF::TopoSortPlugins(SortedDeps, AllDeps, OutPluginDeps);

		// A parent whose every claim was gated out owns no companion here, but still holds them against unmount.
		const TArray<FString> PreservedNames = InOutPluginNames;

		InOutPluginNames.Reset();
		for (const FString& Dep : SortedDeps)
		{
			if (InOutPluginToTestCompanion.Contains(Dep) || PreservedNames.Contains(Dep))
			{
				InOutPluginNames.Add(Dep);
			}
		}
		OnComplete();
		return;
	}

	TSharedRef<UE::MTF::Private::FExpandWithDepsContext> Ctx = MakeShared<UE::MTF::Private::FExpandWithDepsContext>();
	Ctx->InOutPluginNames = &InOutPluginNames;
	Ctx->InOutPluginToTestCompanion = &InOutPluginToTestCompanion;
	Ctx->InOutResolvedNameCache = &InOutResolvedNameCache;
	Ctx->InOutDepConfigs = &InOutDepConfigs;
	Ctx->InOutOwnerByCompanion = &InOutOwnerByCompanion;
	Ctx->OutPluginDeps = OutPluginDeps;
	Ctx->OnComplete = MoveTemp(OnComplete);
	Ctx->IsCancelled = MoveTemp(IsCancelled);
	Ctx->DepQueue = MoveTemp(DepQueue);
	Ctx->AllDeps = MoveTemp(AllDeps);

	// Lambdas defined inside this member function have access to FModularTestRunner private methods.
	Ctx->LoadTestCompanions = [IsCancelled = Ctx->IsCancelled](const TArray<FModularTestUnresolvedPluginRef>& Names, FModularTestResolvedNameCache& Cache, TFunction<void(TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>)> Cb)
	{
		FModularTestRunner::LoadTestCompanions(Names, Cache, MoveTemp(Cb), IsCancelled);
	};
	Ctx->RunDeferredDiscovery = [](const TMultiMap<FString, FString>& Map)
	{
		FModularTestRunner::RunDeferredDiscovery(Map);
	};

	ProcessNextDep(Ctx);
}

bool FModularTestRunner::DoesEntryAllowSuite(const FModularTestConfigEntry& Entry, FStringView SuiteClassName)
{
	if (Entry.Suites.IsEmpty())
	{
		return true;
	}

	for (const FString& Allowed : Entry.Suites)
	{
		if (Allowed.Equals(FString(SuiteClassName), ESearchCase::CaseSensitive))
		{
			return true;
		}

		FString Trimmed = Allowed;
		if (Trimmed.StartsWith(TEXT("U")))
		{
			Trimmed.RemoveAt(0, 1);
		}

		FString SuiteTrimmed(SuiteClassName);
		if (SuiteTrimmed.StartsWith(TEXT("U")))
		{
			SuiteTrimmed.RemoveAt(0, 1);
		}

		if (Trimmed.Equals(SuiteTrimmed, ESearchCase::CaseSensitive))
		{
			return true;
		}
	}

	return false;
}

bool FModularTestRunner::IsTestCompanionPlugin(const IPlugin& Plugin)
{
	return UE::MTF::IsTestCompanionPlugin(Plugin);
}

void FModularTestRunner::SortByDependencyOrder(TArray<FString>& InOutPluginNames, TMap<FString, TSet<FString>>* OutPluginDeps)
{
	if (InOutPluginNames.Num() <= 1)
	{
		return;
	}

	TSet<FString> NameSet(InOutPluginNames);
	UE::MTF::TopoSortPlugins(InOutPluginNames, NameSet, OutPluginDeps);
}

#endif // WITH_MODULAR_TEST_RUNNER
