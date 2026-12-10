// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_MODULAR_TEST_RUNNER

#include "Misc/DelegateFilter.h"
#include "ModularTest.h"
#include "ModularTestDiscovery.h"
#include "ModularTestLiveStatus.h"

class IModularTestDiscoveryProvider;
class IPlugin;
struct FModularTestBucket;

/** Carries the outer Test (for tag/gate checks) and the registered FullPath (for the name substring filter). */
struct FModularTestFilterCandidate
{
	const UModularTest* Test = nullptr;
	FStringView FullPath;

	/** True when a positive tag filter selected this test by its tags; force-runs an opt-out like a matching name filter. */
	bool bTagFilterMatched = false;
};

using FModularTestFilter = TDelegateFilter<const FModularTestFilterCandidate&>;

/** The knob overrides one run carries. Unset members leave the cmdline/settings/suite behavior in place. */
struct FModularTestRunOverrides
{
	/** Engaged values are absolute: true suppresses timeouts, false enforces them even under a debugger or -MTF.NoTimeouts. */
	TOptional<bool> SuspendTimeouts;

	/** Beats the cmdline/settings max; must be > 0.0 when engaged. Not applied while SuspendTimeouts applies true. */
	TOptional<double> TimeoutScale;

	TOptional<bool> RecycleEnv;
};

namespace UE::MTF
{
	// Game-thread-only runtime override for env recycle between tests; a set value beats both the suite opt-in and the cmdline flag.
	MODULARTESTRUNNER_API void SetEnvRecycleOverride(TOptional<bool> Override);

	// The raw override state, for callers that save and restore around their own set.
	MODULARTESTRUNNER_API TOptional<bool> GetEnvRecycleOverride();

	MODULARTESTRUNNER_API bool IsEnvRecycleRequested(const UModularTestSuite& Suite);

	// Run-override lifecycle: registration applies the overrides its params carry and the run boundary releases them. Exported for the framework self-tests.
	// The run-wide holds (the MessageLog popup suppression and the Python content allow-all override) are ref-counted, so each Apply needs exactly one
	// Release: the registration's hold is released once by its executor at the run boundary, or by the runner when no executor took it. Registration and
	// cancel also release unconditionally to clear a replaced run's leftovers; a release with nothing held is a no-op. Only the self-tests nest pairs.
	MODULARTESTRUNNER_API void ApplyRunOverrides(const FModularTestRunOverrides& Overrides);
	MODULARTESTRUNNER_API void ReleaseAppliedRunOverrides();
	// Applies only the knob overrides, without taking a run-wide hold; for restoring an enclosing run's knobs that a nested release cleared.
	MODULARTESTRUNNER_API void ApplyRunOverrideKnobs(const FModularTestRunOverrides& Overrides);
	MODULARTESTRUNNER_API bool AreRunOverridesApplied();
}

/**
 * This stores a cache of resolved test companion plugin names, and can be used to resolve/unresolve plugin names 
 * for test companion plugins that have previously been processed, without needing to go via a IModularTestResolver.
 */
class FModularTestResolvedNameCache
{
public:
	void AddResolvedName(const FModularTestUnresolvedPluginRef& UnresolvedName, const FString& ResolvedName)
	{
		UnresolvedToResolvedMapping.Add(UnresolvedName, ResolvedName);
		ResolvedToUnresolvedMapping.Add(ResolvedName, UnresolvedName);
	}

	FString ResolvePluginName(const FModularTestUnresolvedPluginRef& UnresolvedName) const
	{
		return UnresolvedToResolvedMapping.FindRef(UnresolvedName);
	}

	FModularTestUnresolvedPluginRef UnresolvePluginName(const FString& ResolvedName) const
	{
		return ResolvedToUnresolvedMapping.FindRef(ResolvedName);
	}

	bool IsEmpty() const
	{
		check(UnresolvedToResolvedMapping.IsEmpty() == ResolvedToUnresolvedMapping.IsEmpty());
		return UnresolvedToResolvedMapping.IsEmpty();
	}

private:
	TMap<FModularTestUnresolvedPluginRef, FString> UnresolvedToResolvedMapping;
	TMap<FString, FModularTestUnresolvedPluginRef> ResolvedToUnresolvedMapping;
};

/**
 * Parameters for a test run. Filled by console commands or programmatic callers.
 */
struct FModularTestRunParams
{
	/** Run tests for these specific plugin names. Empty = honor bRunAll. */
	TArray<FModularTestUnresolvedPluginRef> PluginNames;

	/** Run tests for all discovered companion plugins. Ignored if PluginNames is non-empty. */
	bool bRunAll = false;

	/** Test dependencies first. Walks each plugin's .uplugin deps leaf-first, runs their tests before the target.
	 *  Skips target if a dep fails. Only works for plugin-to-plugin deps (.uplugin Plugins array).
	 *  Module-level deps (Build.cs) are not queryable at runtime and won't be walked. */
	bool bTestDependencies = false;

	/** Requests engine exit when discovery or selection leaves no runnable tests (under -Unattended / commandlet).
	 *  Discovery errors and named companion failures exit nonzero; otherwise empty bulk sweeps exit zero.
	 *  Set by Run/RunAll commands; false for Mount commands. */
	bool bExitOnEmpty = false;

	/** Log the resolved dispatch order and skip execution, registering nothing. Exits the process only where
	 *  bExitOnEmpty already would: under -Unattended or as a commandlet. Ignored by the Mount commands. */
	bool bListTestOrder = false;

	/** Run the same filter N times in the same process via FAutomation's pass loop. Counts
	 *  and timers accumulate across passes; one ModularTestSummary at the end. Values < 1 clamp to 1. */
	int32 RunCount = 1;

	/** Only run tests that pass this filter. */
	TUniquePtr<FModularTestFilter> TestFilter;

	MODULARTESTRUNNER_API static TUniquePtr<FModularTestFilter> CreateNameFilter(const FString& TestNameFilter, bool bIsRunAll = false);

	/** Per-run tag filter expression. Composes with the global -TagFilter=
	 *  cmdline value (read from Automation.TestTagGlobalFilter CVar) via AND. Empty = no per-run filter. */
	FString TagFilter;

	/** Scope requested per named plugin ref, as a standalone test config file spells it. Narrows what that
	 *  plugin's own resolved entries contribute. Entries with no Suites and no TagFilter narrow nothing. */
	FModularTestConfig RequestedScope;

	/** Knob overrides applied for exactly this run: pushed at registration, before discovery evaluates
	 *  opt-out gates, and released when the run ends - completion, cancel, refusal, or replacement. */
	FModularTestRunOverrides Overrides;

	/** Deliver OnComplete with an empty list when discovery is cancelled or superseded instead of dropping it.
	 *  Required by a caller that awaits OnComplete; the delivery is deferred a tick, so it can run after a
	 *  newer registration has begun. */
	bool bCompletesOnCancel = false;
};

/** The parent that discovers one mounted companion, and every parent claiming it. */
struct FModularTestCompanionOwner
{
	FString OwnerName;

	// Caller order, owner included: each test goes to the first of these whose entry admits it. Appended before the
	// election, so a companion whose owner election found no usable entry still lists its claimants with OwnerName empty.
	TArray<FString> ClaimantsInClaimOrder;
};

/** Keyed by resolved companion name, so two spellings of the same plugin cannot each claim it. */
using FModularTestCompanionOwners = TMap<FString, FModularTestCompanionOwner>;

/** One bucket, the tests the partition gave it, and the dispatch band its companion sorts into. */
struct FModularTestBucketPlan
{
	TSharedRef<FModularTestBucket> Bucket;
	TArray<FString> TestPaths;
	TArray<UModularTest*> TestObjects;
	TArray<FString> InnerSpecPaths;
	FString SuiteDisplayName;
	int32 BandBase = 0;
};

/** One registered parent, paired with the caller ref that produced it. Refs stay in the caller's unresolved space. */
struct FModularTestRegisteredParentRecord
{
	FModularTestUnresolvedPluginRef Ref;
	FString ParentName;
};

// A "Then" prerequisite this host never mounted, so it has no resolved name for the usual edge to key on.
struct FModularTestUnhostedPrerequisite
{
	FString Dependent;
	FString PrerequisiteRef;
	bool bPrerequisiteFailed = false;
};

enum class EModularTestUnmountOutcome : uint8
{
	Unmounted,
	Refused,
	NotRegistered,
	UnmountFailed
};

struct FModularTestUnmountParentResult
{
	FModularTestUnresolvedPluginRef ParentRef;
	EModularTestUnmountOutcome Outcome = EModularTestUnmountOutcome::NotRegistered;
	FString Reason;
};

struct FModularTestUnmountPluginFacts
{
	bool bKnown = false;
	bool bExplicitlyLoaded = false;
	bool bCanContainVerse = false;
	bool bIsGameFeature = false;
	FString NonReloadableModule;
};

struct FModularTestUnmountPlan
{
	TArray<FModularTestUnmountParentResult> ParentResults;
	TArray<FModularTestUnresolvedPluginRef> RemainingUnion;
	TArray<FModularTestUnresolvedPluginRef> DroppableCompanions;
	TMap<FModularTestUnresolvedPluginRef, TArray<int32>> ParentResultIndicesByCompanion;
};

struct FModularTestUnmountResult
{
	TArray<FModularTestUnmountParentResult> ParentResults;
	TArray<FString> RegisteredParents;
};

/**
 * Top-level runner. All dispatch funnels through FModularTestExecutor via FAutomation.
 *
 * Flow:
 *   1. Discovery - scan all enabled plugins for TestConfig in .uplugin
 *   2. Mount - MountExplicitlyLoadedPlugin for test companion plugins
 *   3. Deferred discovery per test companion (C++ via module package, BP via AR, Python execution)
 *   4. Dependency expansion + topo sort (if -TestDependencies)
 *   5. Build buckets (FModularTestScheduler), register each with FModularTestExecutor
 *   6. Dispatch via "Automation RunTests <filter>" so FAutomation drives ExecuteTest per test
 */
struct FModularTestRunner
{
	/**
	 * Discover tests and call OnComplete with the sorted resolved plugin list. May span multiple frames
	 * if a registered IModularTestResolver calls its OnComplete callback asynchronously.
	 * InOutTestConfigs, InOutResolvedNameCache and OutOwnerByCompanion must remain valid until OnComplete fires.
	 */
	// ParentsInCallerOrder decides which claimant gets first pick of a shared companion, so it must be the caller's
	// request order and not the config map's iteration order; parents it omits are appended behind the ones it names.
	MODULARTESTRUNNER_API static void DiscoverTests(TMap<FString, FModularTestConfig>& InOutTestConfigs, FModularTestResolvedNameCache& InOutResolvedNameCache, bool bFindDependencies, FModularTestCompanionOwners& OutOwnerByCompanion, TConstArrayView<FString> ParentsInCallerOrder, TFunction<void(TArray<FString>)> OnComplete, TFunction<bool()> IsCancelled = {});

	/**
	 * Joins every registered IModularTestDiscoveryProvider's OnTestCompanionsMounted before calling
	 * OnAllProvidersComplete. Exported for the framework self-tests.
	 */
	MODULARTESTRUNNER_API static void NotifyDiscoveryProvidersOfMountedCompanions(const TArray<FString>& MountedTestCompanionNames, TFunction<void()> OnAllProvidersComplete);

	/**
	 * Discovers, registers with FAutomationTestFramework, and dispatches via GEngine->Exec("Automation RunTests <filter>").
	 * Returns immediately; callers poll IsDiscovering() || IsRunning() for completion. 
	 * Unattended/commandlet exit-on-complete is handled by FModularTestExecutor::HandleOnTestsComplete.
	 */
	MODULARTESTRUNNER_API static void RunTests(FModularTestRunParams Params);

	/**
	 * Discover tests and register them with FAutomationTestFramework without dispatching.
	 * Used for UI/Session-Frontend browsing. RunTests() calls this internally.
	 * OnComplete fires on the game thread with the resolved parent list, possibly partial after companion discovery failures.
	 * May span multiple frames if a registered IModularTestResolver is asynchronous.
	 */
	MODULARTESTRUNNER_API static void RegisterWithAutomation(FModularTestRunParams Params, TFunction<void(TArray<FString>)> OnComplete = {});

	MODULARTESTRUNNER_API static void CancelTests();

	/** Broadcast at the start of every CancelTests, whatever triggered it, so a host can tell a cancel of its operation from a supersede. */
	MODULARTESTRUNNER_API static FSimpleMulticastDelegate& OnTestsCanceled();

	/** Unregister all adapters and the executor from FAutomationTestFramework. */
	MODULARTESTRUNNER_API static void UnregisterFromAutomation();

	MODULARTESTRUNNER_API static void ListLoadedTests();

	MODULARTESTRUNNER_API static bool DoesEntryAllowSuite(const FModularTestConfigEntry& Entry, FStringView SuiteClassName);

	/** True if Plugin is explicitly-loaded and depends on ModularTestFramework - the shape of a plugin that can host tests directly. */
	MODULARTESTRUNNER_API static bool IsTestCompanionPlugin(const IPlugin& Plugin);

	MODULARTESTRUNNER_API static FString ComposeTagFilterForTest(const FString& GlobalTagFilter, const FString& EntryTagFilter);

	/** True when the expression cannot match an untagged test, i.e. it selects on tags rather than merely excluding. */
	MODULARTESTRUNNER_API static bool IsPositiveTagFilterForTest(const FString& TagFilterExpression);

	/** Returns true if an executor test run is active (from the moment RunTests queues its dispatch until
	 *  OnTestsComplete). External consumers (UI, tooling) poll this for completion. */
	MODULARTESTRUNNER_API static bool IsRunning();

	/** Snapshot of the run/phase currently in flight. Default-constructed when no executor is registered. */
	MODULARTESTRUNNER_API static FModularTestLiveStatus GetLiveRunStatus();

	/** Returns true while a RegisterWithAutomation call is in progress but not yet complete. */
	MODULARTESTRUNNER_API static bool IsDiscovering();

	/**
	 * Discover test companion configs and call OnComplete with the results. May span multiple frames
	 * if a registered IModularTestResolver calls its OnComplete callback asynchronously.
	 */
	// OutParentsInCallerOrder receives each resolved parent in the order Params.PluginNames named its refs; it must
	// outlive OnComplete. Without it a caller has no sound way to recover that order from the returned map.
	MODULARTESTRUNNER_API static void DiscoverTestCompanions(const FModularTestRunParams& Params, TFunction<void(TMap<FString, FModularTestConfig>)> OnComplete, TFunction<bool()> IsCancelled = {}, TArray<FString>* OutParentsInCallerOrder = nullptr);

	// Unset when the two scopes share no suite: a filter that selects nothing must run nothing rather than widen back to everything.
	MODULARTESTRUNNER_API static TOptional<FModularTestConfigEntry> NarrowEntryToScope(const FModularTestConfigEntry& ResolvedEntry, const FModularTestConfigEntry& ScopeEntry);

	// ScopeEntry is the caller's request for the ref that resolved to ParentName; null leaves the resolved config untouched.
	// Narrowing happens before the merge so two refs landing on one parent cannot inherit each other's scope.
	// OutUnhonouredScopeReasons reports one thing: this scope narrowed the parent away to nothing. Scopes are never
	// merged, so there is nothing a second ref can ask for that this cannot express. A ref named several times gets one
	// call per slice, and only a ref whose every slice came back empty went unhonoured. The caller records the reasons,
	// so a superseded run cannot write into its replacement.
	MODULARTESTRUNNER_API static void AddScopedConfigForParent(TMap<FString, FModularTestConfig>& InOutConfigsByParent, const FString& ParentName, const FModularTestConfigEntry* ScopeEntry, const FModularTestConfig& ResolvedConfig, TArray<FString>* OutUnhonouredScopeReasons = nullptr);

	/** Expands a standalone test config file into the plugins to run and the scope each named ref asked for. */
	MODULARTESTRUNNER_API static void ApplyTestConfigFileToRunParams(FModularTestConfig FileConfig, FModularTestRunParams& InOutParams);

	MODULARTESTRUNNER_API static void SortByDependencyOrder(TArray<FString>& InOutPluginNames, TMap<FString, TSet<FString>>* OutPluginDeps = nullptr);

	// Pinned owners survive a later pass so a dependency discovers through the existing owner instead of mounting the same companion twice.
	// Claim order follows ClaimingParents, which is the caller's order; the owner election is by scope width and does not reorder it.
	MODULARTESTRUNNER_API static void MergeSharedCompanionClaims(TMap<FString, FModularTestConfig>& InOutConfigs, TConstArrayView<FString> ClaimingParents, const TMap<FModularTestUnresolvedPluginRef, FString>& LoadedCompanionNames, FModularTestCompanionOwners& InOutOwners);

	// Only the owner discovers a companion, so every other claimant needs the owner's discovered classes copied onto its own registration.
	MODULARTESTRUNNER_API static void MirrorOwnerRegistrationsToClaimants(const FModularTestCompanionOwners& Owners);

	// Keyed on the companion so every claimant's slice of it shares one band; a dependent sorts into a later band and
	// therefore cannot run against a prerequisite that is only half-executed.
	MODULARTESTRUNNER_API static int32 ComputeBucketBandBase(int32 CompanionPriority, int32 EnvRank);

	// Every claimant of a companion except the one that discovered it. A discovery failure yields no tests for any of
	// them, and only the owner is blamed for it, so these are the names that failure has to reach by fan-out.
	MODULARTESTRUNNER_API static TMap<FString, TSet<FString>> BuildNonOwnerClaimantsByCompanion(const FModularTestCompanionOwners& Owners);

	// The claim step discovery performs: orders the parents, then merges. Kept composed so the order a run actually
	// claims in is reachable from a test, not only the ordering rule in isolation.
	MODULARTESTRUNNER_API static void MergeSharedCompanionClaimsInCallerOrder(TMap<FString, FModularTestConfig>& InOutConfigs, TConstArrayView<FString> ParentsInCallerOrder, const TMap<FModularTestUnresolvedPluginRef, FString>& LoadedCompanionNames, FModularTestCompanionOwners& InOutOwners);

	// Claim order is the caller's: parents ParentsInCallerOrder names come first, then whatever dependency expansion added.
	MODULARTESTRUNNER_API static TArray<FString> OrderClaimingParents(const TMap<FString, FModularTestConfig>& Configs, TConstArrayView<FString> ParentsInCallerOrder);

	// The whole registration pipeline behind one call so production and the self-tests exercise the same wiring:
	// mirror, sort priorities, buckets, tag registration, partition, band. Zero-test buckets are returned, not dropped.
	MODULARTESTRUNNER_API static TArray<FModularTestBucketPlan> BuildBucketRegistrationPlans(const TArray<FString>& PluginNames, const TMap<FString, FModularTestConfig>& Configs, const FModularTestResolvedNameCache& ResolvedNameCache, const FModularTestRunParams& Params, const FModularTestCompanionOwners& Owners);

	// OutDiscoveryParents also carries parents whose every claim was gated out, which still hold those companions against unmount.
	MODULARTESTRUNNER_API static TMultiMap<FString, FString> BuildDiscoveryPairs(const TMap<FString, FModularTestConfig>& Configs, const TMap<FModularTestUnresolvedPluginRef, FString>& LoadedCompanionNames, const FModularTestCompanionOwners& Owners, TArray<FString>& OutDiscoveryParents);

	// Only the elected owner was asked to discover a companion, so a claimant that lost the election is never blamed for its failure.
	MODULARTESTRUNNER_API static TSet<FString> CollectParentsBlamedForFailedCompanions(const TMap<FString, FModularTestConfig>& Configs, const TSet<FString>& FailedCompanions, const FModularTestCompanionOwners& Owners, TFunctionRef<FString(const FModularTestUnresolvedPluginRef&)> ResolveCompanionName);

	// "Then" edges whose prerequisite has no resolved name; keyed off a recorded refusal or failure, so one that
	// mounted and merely selected nothing carries neither and stays ungating. Values are unresolved refs, not names.
	MODULARTESTRUNNER_API static TArray<FModularTestUnhostedPrerequisite> FindUnhostedPrerequisiteEdges(const TMap<FString, FModularTestConfig>& Configs, const FModularTestResolvedNameCache& ResolvedNameCache);

	// Callers must pre-populate InOutPluginToTestCompanion with seed plugin -> companion entries; ExpandWithDependencies only adds transitive-dep entries.
	// InOutOwners must already hold the seed pass's elections: this only merges {DepName}, so an empty map lets a dependency own a companion the seeds discover and register it twice.
	// OnComplete fires on the game thread after all transitive dependency companions are loaded and discovered.
	// All ref parameters must remain valid until OnComplete fires.
	MODULARTESTRUNNER_API static void ExpandWithDependencies(TArray<FString>& InOutPluginNames, TMultiMap<FString, FString>& InOutPluginToTestCompanion, FModularTestResolvedNameCache& InOutResolvedNameCache, TMap<FString, FModularTestConfig>& InOutDepConfigs, FModularTestCompanionOwners& InOutOwners, TMap<FString, TSet<FString>>* OutPluginDeps, TFunction<void()> OnComplete, TFunction<bool()> IsCancelled = {});

	// Depth-first pre-order walk over the TestConfig-references graph rooted at SeedPlugins.
	// Each TestConfig entry's TestPlugin is looked up in Configs to recurse before assigning a priority to the entry itself.
	// Cycles are rejected with a diagnostic and the offending plugin is treated as a leaf (its remaining children are not visited).
	MODULARTESTRUNNER_API static void AssignSortPriorities(const TArray<FString>& SeedPlugins, const TMap<FString, FModularTestConfig>& Configs, const FModularTestResolvedNameCache& ResolvedNameCache, TMap<FString, int32>& OutNameToPriority);

	/** Every seed name when the union's buckets collectively yield at least one registerable test, none otherwise; tag filters are not applied. */
	MODULARTESTRUNNER_API static TArray<FString> AssembleRegisteredParents(const TArray<FString>& PluginNames, const TArray<FModularTestBucket>& Buckets, const TMap<FString, FModularTestConfig>& Configs, const FModularTestResolvedNameCache& ResolvedNameCache, const FModularTestRunParams& Params);

	/** Pairs each registered parent name with the caller ref that produced it. Name refs match directly, Verse-path refs match through GetVersePathForPlugin, unmatched names synthesize a name ref. */
	MODULARTESTRUNNER_API static TArray<FModularTestRegisteredParentRecord> BuildRegisteredParentRecords(const TArray<FString>& RegisteredParents, const TArray<FModularTestUnresolvedPluginRef>& CallerRefs, TFunctionRef<FString(const FString&)> GetVersePathForPlugin);

	/** Snapshot of the records captured by the most recent successful registration; empty when nothing is registered. */
	MODULARTESTRUNNER_API static TArray<FModularTestRegisteredParentRecord> GetRegisteredParentRecords();

	MODULARTESTRUNNER_API static FModularTestUnmountPlan ComputeUnmountPlan(const TArray<FModularTestUnresolvedPluginRef>& TargetParentRefs, const TArray<FModularTestRegisteredParentRecord>& RegisteredParents, const TMap<FString, FModularTestConfig>& ConfigsByParent, const TArray<FModularTestUnresolvedPluginRef>& ActiveCompanionRefs, TFunctionRef<FModularTestUnmountPluginFacts(const FModularTestUnresolvedPluginRef&)> GetCompanionFacts);

	/** Unregisters the targets' tests (rebuilding the remaining union's registration) and content-only-unmounts companions no remaining parent needs. OnComplete fires on the game thread. */
	MODULARTESTRUNNER_API static void UnmountPlugins(TArray<FModularTestUnresolvedPluginRef> ParentRefs, TFunction<void(FModularTestUnmountResult)> OnComplete = {});

private:
	static void LoadTestCompanions(const TArray<FModularTestUnresolvedPluginRef>& TestCompanionNames, FModularTestResolvedNameCache& InOutResolvedNameCache, TFunction<void(TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>)> OnComplete, TFunction<bool()> IsCancelled = {});
	static void RunDeferredDiscovery(const TMultiMap<FString, FString>& PluginToTestCompanion);

	static TArray<IModularTestDiscoveryProvider*> GetDiscoveryProviders();
};

#endif // WITH_MODULAR_TEST_RUNNER
