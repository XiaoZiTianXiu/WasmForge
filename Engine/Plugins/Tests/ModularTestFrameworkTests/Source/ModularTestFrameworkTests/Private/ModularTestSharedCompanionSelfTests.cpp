// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestSharedCompanionSelfTests.h"

#include "MTFPluginMount.h"
#include "Features/IModularFeatures.h"
#include "ModularTestResolverHandles.h"
#include "IModularTestResolver.h"
#include "ModularTestConfig.h"
#include "ModularTestExecutor.h"
#include "ModularTestRegistry.h"
#include "ModularTestRunner.h"
#include "ModularTestScheduler.h"
#include "ModularTestSelfTests.h"
#include "Misc/ScopeExit.h"

#if WITH_MODULAR_TEST_RUNNER

namespace UE::MTF::SharedCompanionSelfTests
{

// Refuses a scripted number of attempts and succeeds after, so a test can drive the mount phase's own paths against
// a ref of its own. The success names an already-mounted plugin because MountTestCompanions verifies the resolved
// name with IPluginManager before it treats a handle as loaded.
class FMTFScriptedMountResolver : public IModularTestResolver
{
public:
	explicit FMTFScriptedMountResolver(int32 InRefusalsBeforeSuccess)
		: RefusalsBeforeSuccess(InRefusalsBeforeSuccess)
	{
	}

	int32 GetPriority() const override
	{
		return 0;
	}

	void ResolvePlugins(TConstArrayView<FModularTestUnresolvedPluginRef> PluginsToResolve, TFunction<void(TArray<FModularTestResolvedPluginResult>)> OnComplete, TFunction<bool()> IsCancelled, const TOptional<EModularTestResolutionPreference>& ResolutionPreference) override
	{
		TArray<FModularTestResolvedPluginResult> Results;

		for (const FModularTestUnresolvedPluginRef& Ref : PluginsToResolve)
		{
			if (AttemptCount < RefusalsBeforeSuccess)
			{
				Results.Add(FModularTestResolvedPluginResult{ Ref, MakeError(FText::FromString(TEXT("probe refused on the first attempt"))) });
			}
			else
			{
				TSharedRef<IModularTestResolvedPluginHandle> Handle = MakeShared<FBasicModularTestResolvedPluginHandle>(TEXT("ModularTestFrameworkTests"), AsWeak());
				Results.Add(FModularTestResolvedPluginResult{ Ref, MakeValue(Handle) });
			}
		}

		AttemptCount++;
		OnComplete(MoveTemp(Results));
	}

	int32 RefusalsBeforeSuccess = 0;
	int32 AttemptCount = 0;
};

// WaitForResolversReady polls every registered resolver, so an ambient one left registered would gate these mounts.
struct FMTFResolverIsolation
{
	FMTFResolverIsolation()
	{
		Saved = IModularFeatures::Get().GetModularFeatureImplementations<IModularTestResolver>(IModularTestResolver::FeatureName);

		for (IModularTestResolver* Resolver : Saved)
		{
			IModularFeatures::Get().UnregisterModularFeature(IModularTestResolver::FeatureName, Resolver);
		}
	}

	~FMTFResolverIsolation()
	{
		for (IModularTestResolver* Resolver : Saved)
		{
			IModularFeatures::Get().RegisterModularFeature(IModularTestResolver::FeatureName, Resolver);
		}
	}

	TArray<IModularTestResolver*> Saved;
};

// Owns everything a mount-phase spec must undo. Held by every callback in the chain, so the last one released tears
// down and completes the spec no matter which assertion returned early. The ref is the spec's own, never a plugin the
// enclosing run is tracking, so teardown is a plain erase rather than a save and restore it cannot do completely:
// the mount-phase ownership mark is private to the mount layer and no test can put one back.
struct FMTFScriptedMountProbe
{
	FMTFScriptedMountProbe(FString InProbeRef, int32 InRefusalsBeforeSuccess, TFunction<void()> InDone)
		: ProbeRef(MoveTemp(InProbeRef))
		, Done(MoveTemp(InDone))
		, Resolver(MakeShared<FMTFScriptedMountResolver>(InRefusalsBeforeSuccess))
	{
		IModularFeatures::Get().RegisterModularFeature(IModularTestResolver::FeatureName, &Resolver.Get());
	}

	~FMTFScriptedMountProbe()
	{
		IModularFeatures::Get().UnregisterModularFeature(IModularTestResolver::FeatureName, &Resolver.Get());

		UE::MTF::RemoveCompanionFailureReason(ProbeRef);
		UE::MTF::RemoveCompanionSkipReason(ProbeRef);

		Done();
	}

	FString ProbeRef;
	TFunction<void()> Done;

	// Declared after Done so teardown order stays obvious: the resolver outlives every callback holding this.
	FMTFResolverIsolation Isolation;
	TSharedRef<FMTFScriptedMountResolver> Resolver;
};

static FModularTestConfigEntry MakeEntry(const TCHAR* Companion, const TArray<FString>& Suites, const TCHAR* TagFilter)
{
	FModularTestConfigEntry Entry;
	Entry.TestPlugin = FModularTestUnresolvedPluginRef(Companion);
	Entry.Suites = Suites;
	Entry.TagFilter = TagFilter;

	return Entry;
}

static void AddParent(TMap<FString, FModularTestConfig>& InOutConfigs, const TCHAR* ParentName, FModularTestConfigEntry Entry)
{
	FModularTestConfig& Config = InOutConfigs.FindOrAdd(ParentName);
	Config.Entries.Add(MoveTemp(Entry));
}

static const FModularTestConfigEntry* FindEntry(const TMap<FString, FModularTestConfig>& Configs, const TCHAR* ParentName, const TCHAR* Companion)
{
	const FModularTestConfig* Config = Configs.Find(ParentName);

	return Config ? Config->FindMatchingEntry(FModularTestUnresolvedPluginRef(Companion)) : nullptr;
}

// These specs mount every companion under its own name, so the resolved map is an identity over the refs the configs name.
static TMap<FModularTestUnresolvedPluginRef, FString> MakeLoadedNames(const TMap<FString, FModularTestConfig>& Configs)
{
	TMap<FModularTestUnresolvedPluginRef, FString> LoadedNames;

	for (const TPair<FString, FModularTestConfig>& Parent : Configs)
	{
		for (const FModularTestConfigEntry& Entry : Parent.Value.Entries)
		{
			LoadedNames.Add(Entry.TestPlugin, Entry.TestPlugin.ToString());
		}
	}

	return LoadedNames;
}

static FString OwnerOf(const FModularTestCompanionOwners& Owners, const TCHAR* ResolvedCompanion)
{
	const FModularTestCompanionOwner* Ownership = Owners.Find(ResolvedCompanion);

	return Ownership ? Ownership->OwnerName : FString();
}

static FString ResolveRefAsName(const FModularTestUnresolvedPluginRef& CompanionRef)
{
	return CompanionRef.ToString();
}

// A spec asserting a claimant is NOT marked proves nothing unless the pipeline really recorded that claimant first.
static bool IsNonOwnerClaimant(const TMap<FString, TSet<FString>>& NonOwnerClaimantsByCompanion, const TCHAR* Companion, const TCHAR* Claimant)
{
	const TSet<FString>* NonOwnerClaimants = NonOwnerClaimantsByCompanion.Find(Companion);

	return NonOwnerClaimants && NonOwnerClaimants->Contains(Claimant);
}

static int32 CountPathsContaining(const TArray<FModularTestBucketPlan>& Plans, const FString& ParentName, const TCHAR* TestClassName)
{
	int32 MatchCount = 0;

	for (const FModularTestBucketPlan& Plan : Plans)
	{
		if (Plan.Bucket->PluginName != ParentName)
		{
			continue;
		}

		for (const FString& TestPath : Plan.TestPaths)
		{
			if (TestPath.Contains(TestClassName))
			{
				++MatchCount;
			}
		}
	}

	return MatchCount;
}

static int32 CountAllPaths(const TArray<FModularTestBucketPlan>& Plans)
{
	int32 TotalPaths = 0;

	for (const FModularTestBucketPlan& Plan : Plans)
	{
		TotalPaths += Plan.TestPaths.Num();
	}

	return TotalPaths;
}

static const FModularTestBucketPlan* FindPlanWithTests(const TArray<FModularTestBucketPlan>& Plans, const FString& ParentName)
{
	return Plans.FindByPredicate([&ParentName](const FModularTestBucketPlan& Plan) { return Plan.Bucket->PluginName == ParentName && !Plan.TestPaths.IsEmpty(); });
}

} // namespace UE::MTF::SharedCompanionSelfTests

#endif // WITH_MODULAR_TEST_RUNNER

void USelfTest_SharedCompanionClaims_Spec::Define()
{
#if WITH_MODULAR_TEST_RUNNER
	using namespace UE::MTF::SharedCompanionSelfTests;

	const FString SharedCompanion(TEXT("SharedTests"));

	Describe(TEXT("Shared companion ownership"), [this, SharedCompanion]()
	{
		// AlphaParent sorts first but is scoped; electing by name instead of by width would hand it the companion.
		It(TEXT("gives a companion claimed by two parents to the widest claimant, not the first by name"), [this, SharedCompanion]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("AlphaParent"), MakeEntry(TEXT("SharedTests"), { TEXT("UNarrowSuite") }, TEXT("[Smoke]")));
			AddParent(Configs, TEXT("ZuluParent"), MakeEntry(TEXT("SharedTests"), {}, TEXT("")));

			FModularTestCompanionOwners OwnerByCompanion;
			const TArray<FString> ClaimingParents = { TEXT("AlphaParent"), TEXT("ZuluParent") };

			FModularTestRunner::MergeSharedCompanionClaims(Configs, ClaimingParents, MakeLoadedNames(Configs), OwnerByCompanion);

			TEST_REQUIRE_EQUAL_INT(TEXT("Exactly one companion owned"), OwnerByCompanion.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("Widest claimant owns it"), OwnerOf(OwnerByCompanion, *SharedCompanion), TEXT("ZuluParent"));
		});

		It(TEXT("never narrows the owner when folding in a scoped claimant"), [this, SharedCompanion]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("AlphaParent"), MakeEntry(TEXT("SharedTests"), { TEXT("UNarrowSuite") }, TEXT("[Smoke]")));
			AddParent(Configs, TEXT("ZuluParent"), MakeEntry(TEXT("SharedTests"), {}, TEXT("")));

			FModularTestCompanionOwners OwnerByCompanion;
			const TArray<FString> ClaimingParents = { TEXT("AlphaParent"), TEXT("ZuluParent") };

			FModularTestRunner::MergeSharedCompanionClaims(Configs, ClaimingParents, MakeLoadedNames(Configs), OwnerByCompanion);

			const FString OwnerName = OwnerOf(OwnerByCompanion, *SharedCompanion);
			const FModularTestConfigEntry* OwnerEntry = FindEntry(Configs, *OwnerName, TEXT("SharedTests"));

			TEST_ASSERT_EQUAL_STRING(TEXT("Unconstrained claimant owns it"), OwnerName, TEXT("ZuluParent"));
			TEST_REQUIRE_TRUE(TEXT("Owner entry survives"), OwnerEntry != nullptr);
			TEST_ASSERT_TRUE(TEXT("Suites stay unconstrained"), OwnerEntry->Suites.IsEmpty());
			TEST_ASSERT_TRUE(TEXT("TagFilter stays unconstrained"), OwnerEntry->TagFilter.IsEmpty());
		});

		// Neither claimant's scope covers the other. Widening either one would run tests the parent never asked for.
		It(TEXT("leaves disjoint suite allow-lists apart so each parent keeps only its own suite"), [this, SharedCompanion]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("ParentX"), MakeEntry(TEXT("SharedTests"), { TEXT("USuiteX") }, TEXT("")));
			AddParent(Configs, TEXT("ParentY"), MakeEntry(TEXT("SharedTests"), { TEXT("USuiteY") }, TEXT("")));

			FModularTestCompanionOwners OwnerByCompanion;
			const TArray<FString> ClaimingParents = { TEXT("ParentX"), TEXT("ParentY") };

			FModularTestRunner::MergeSharedCompanionClaims(Configs, ClaimingParents, MakeLoadedNames(Configs), OwnerByCompanion);

			TEST_ASSERT_EQUAL_STRING(TEXT("Sorted-first claimant breaks the tie"), OwnerOf(OwnerByCompanion, *SharedCompanion), TEXT("ParentX"));

			const FModularTestConfigEntry* FirstEntry = FindEntry(Configs, TEXT("ParentX"), TEXT("SharedTests"));
			const FModularTestConfigEntry* SecondEntry = FindEntry(Configs, TEXT("ParentY"), TEXT("SharedTests"));

			TEST_REQUIRE_TRUE(TEXT("Both entries survive"), FirstEntry != nullptr && SecondEntry != nullptr);

			TEST_ASSERT_TRUE(TEXT("First parent keeps its own suite"), FModularTestRunner::DoesEntryAllowSuite(*FirstEntry, TEXT("USuiteX")));
			TEST_ASSERT_FALSE(TEXT("First parent does not inherit the second's suite"), FModularTestRunner::DoesEntryAllowSuite(*FirstEntry, TEXT("USuiteY")));

			TEST_ASSERT_TRUE(TEXT("Second parent keeps its own suite"), FModularTestRunner::DoesEntryAllowSuite(*SecondEntry, TEXT("USuiteY")));
			TEST_ASSERT_FALSE(TEXT("Second parent does not inherit the first's suite"), FModularTestRunner::DoesEntryAllowSuite(*SecondEntry, TEXT("USuiteX")));
		});

		It(TEXT("leaves two distinct tag filters apart rather than widening either"), [this]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("ParentX"), MakeEntry(TEXT("SharedTests"), { TEXT("USuiteX") }, TEXT("[Smoke]")));
			AddParent(Configs, TEXT("ParentY"), MakeEntry(TEXT("SharedTests"), { TEXT("USuiteY") }, TEXT("[Nightly]")));

			FModularTestCompanionOwners OwnerByCompanion;
			const TArray<FString> ClaimingParents = { TEXT("ParentX"), TEXT("ParentY") };

			FModularTestRunner::MergeSharedCompanionClaims(Configs, ClaimingParents, MakeLoadedNames(Configs), OwnerByCompanion);

			const FModularTestConfigEntry* FirstEntry = FindEntry(Configs, TEXT("ParentX"), TEXT("SharedTests"));
			const FModularTestConfigEntry* SecondEntry = FindEntry(Configs, TEXT("ParentY"), TEXT("SharedTests"));

			TEST_REQUIRE_TRUE(TEXT("Both entries survive"), FirstEntry != nullptr && SecondEntry != nullptr);

			TEST_ASSERT_EQUAL_STRING(TEXT("First parent keeps exactly its own filter"), FirstEntry->TagFilter, TEXT("[Smoke]"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Second parent keeps exactly its own filter"), SecondEntry->TagFilter, TEXT("[Nightly]"));
		});

		It(TEXT("leaves a companion claimed by a single parent exactly as authored"), [this]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("SoloParent"), MakeEntry(TEXT("SoloTests"), { TEXT("USoloSuite") }, TEXT("[Smoke]")));

			FModularTestCompanionOwners OwnerByCompanion;
			const TArray<FString> ClaimingParents = { TEXT("SoloParent") };

			FModularTestRunner::MergeSharedCompanionClaims(Configs, ClaimingParents, MakeLoadedNames(Configs), OwnerByCompanion);

			TEST_ASSERT_EQUAL_STRING(TEXT("Sole claimant owns it"), OwnerOf(OwnerByCompanion, TEXT("SoloTests")), TEXT("SoloParent"));

			const FModularTestConfigEntry* SoloEntry = FindEntry(Configs, TEXT("SoloParent"), TEXT("SoloTests"));

			TEST_REQUIRE_TRUE(TEXT("Entry survives"), SoloEntry != nullptr);
			TEST_ASSERT_EQUAL_INT(TEXT("Suite allow-list untouched"), SoloEntry->Suites.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("Suite untouched"), SoloEntry->Suites[0], TEXT("USoloSuite"));
			TEST_ASSERT_EQUAL_STRING(TEXT("TagFilter untouched"), SoloEntry->TagFilter, TEXT("[Smoke]"));
		});

		// A scoped parent run on its own must not inherit the wider scope it would get alongside the companion's other claimant.
		It(TEXT("keeps a scoped parent's narrow scope when it is the only parent in the run"), [this]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("ScopedParent"), MakeEntry(TEXT("SharedTests"), { TEXT("UMTFSmoke_Suite") }, TEXT("[Smoke]")));
			AddParent(Configs, TEXT("WideParent"), MakeEntry(TEXT("SharedTests"), {}, TEXT("")));

			FModularTestCompanionOwners OwnerByCompanion;
			const TArray<FString> ClaimingParents = { TEXT("ScopedParent") };

			FModularTestRunner::MergeSharedCompanionClaims(Configs, ClaimingParents, MakeLoadedNames(Configs), OwnerByCompanion);

			TEST_ASSERT_EQUAL_STRING(TEXT("Only the requested parent claims"), OwnerOf(OwnerByCompanion, TEXT("SharedTests")), TEXT("ScopedParent"));

			const FModularTestConfigEntry* ScopedEntry = FindEntry(Configs, TEXT("ScopedParent"), TEXT("SharedTests"));

			TEST_REQUIRE_TRUE(TEXT("Entry survives"), ScopedEntry != nullptr);
			TEST_ASSERT_EQUAL_INT(TEXT("Suite allow-list still scoped"), ScopedEntry->Suites.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("Suite still scoped"), ScopedEntry->Suites[0], TEXT("UMTFSmoke_Suite"));
			TEST_ASSERT_EQUAL_STRING(TEXT("TagFilter still scoped"), ScopedEntry->TagFilter, TEXT("[Smoke]"));
		});

		// Keying ownership on the ref instead of the resolved plugin would make each spelling its own claim, and both would register.
		It(TEXT("treats two spellings of one companion as a single claim"), [this]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("AliasParentA"), MakeEntry(TEXT("SharedTests"), { TEXT("UNarrowSuite") }, TEXT("")));
			AddParent(Configs, TEXT("AliasParentB"), MakeEntry(TEXT("/Alt/SharedTests"), {}, TEXT("")));

			TMap<FModularTestUnresolvedPluginRef, FString> LoadedNames;
			LoadedNames.Add(FModularTestUnresolvedPluginRef(TEXT("SharedTests")), TEXT("SharedTests"));
			LoadedNames.Add(FModularTestUnresolvedPluginRef(TEXT("/Alt/SharedTests")), TEXT("SharedTests"));

			FModularTestCompanionOwners OwnerByCompanion;
			const TArray<FString> ClaimingParents = { TEXT("AliasParentA"), TEXT("AliasParentB") };

			FModularTestRunner::MergeSharedCompanionClaims(Configs, ClaimingParents, LoadedNames, OwnerByCompanion);

			TEST_REQUIRE_EQUAL_INT(TEXT("Both spellings collapse to one owned companion"), OwnerByCompanion.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("Unconstrained claimant owns it"), OwnerOf(OwnerByCompanion, TEXT("SharedTests")), TEXT("AliasParentB"));

			TArray<FString> DiscoveryParents;
			const TMultiMap<FString, FString> DiscoveryPairs = FModularTestRunner::BuildDiscoveryPairs(Configs, LoadedNames, OwnerByCompanion, DiscoveryParents);

			TEST_ASSERT_EQUAL_INT(TEXT("One spelling discovers it, the other is gated out"), DiscoveryPairs.Num(), 1);
		});

		// The dependency pass runs after the main pass has already registered; re-electing there would mount the companion twice.
		It(TEXT("keeps the pinned owner's authored scope and queues the later claimant behind it"), [this, SharedCompanion]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("MainParent"), MakeEntry(TEXT("SharedTests"), { TEXT("USuiteX") }, TEXT("[Smoke]")));

			FModularTestCompanionOwners OwnerByCompanion;
			const TArray<FString> MainPassParents = { TEXT("MainParent") };
			const TArray<FString> DepPassParents = { TEXT("DepParent") };

			FModularTestRunner::MergeSharedCompanionClaims(Configs, MainPassParents, MakeLoadedNames(Configs), OwnerByCompanion);

			AddParent(Configs, TEXT("DepParent"), MakeEntry(TEXT("SharedTests"), {}, TEXT("")));

			FModularTestRunner::MergeSharedCompanionClaims(Configs, DepPassParents, MakeLoadedNames(Configs), OwnerByCompanion);

			TEST_ASSERT_EQUAL_STRING(TEXT("Owner stays pinned to the first pass"), OwnerOf(OwnerByCompanion, *SharedCompanion), TEXT("MainParent"));

			const FModularTestConfigEntry* OwnerEntry = FindEntry(Configs, TEXT("MainParent"), TEXT("SharedTests"));

			TEST_REQUIRE_TRUE(TEXT("Owner entry survives"), OwnerEntry != nullptr);
			TEST_ASSERT_TRUE(TEXT("The pinned owner keeps the suite it authored"), FModularTestRunner::DoesEntryAllowSuite(*OwnerEntry, TEXT("USuiteX")));
			TEST_ASSERT_FALSE(TEXT("The dep's unconstrained claim does not widen it"), FModularTestRunner::DoesEntryAllowSuite(*OwnerEntry, TEXT("USuiteY")));
			TEST_ASSERT_EQUAL_STRING(TEXT("The dep's empty filter does not clear it"), OwnerEntry->TagFilter, TEXT("[Smoke]"));

			const TArray<FString>& ClaimOrder = OwnerByCompanion.FindChecked(*SharedCompanion).ClaimantsInClaimOrder;

			TEST_REQUIRE_EQUAL_INT(TEXT("Both passes claim the companion"), ClaimOrder.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("The main pass picks first"), ClaimOrder[0], TEXT("MainParent"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The dependency takes what is left"), ClaimOrder[1], TEXT("DepParent"));
		});
	});

	Describe(TEXT("Shared companion test partition"), [this]()
	{
		const FString PartitionCompanion(TEXT("MTF_SelfTest_PartitionCompanion"));
		const FString ScopedClaimant(TEXT("MTF_SelfTest_ScopedClaimant"));
		const FString OpenClaimant(TEXT("MTF_SelfTest_OpenClaimant"));

		// Only the elected owner is given the discovered classes, exactly as production does; the seam has to mirror them on.
		auto PartitionPlansForClaimOrder = [PartitionCompanion, ScopedClaimant, OpenClaimant](const TArray<FString>& ClaimOrder, TMap<FString, FModularTestConfig>& OutConfigs)
		{
			AddParent(OutConfigs, *ScopedClaimant, MakeEntry(*PartitionCompanion, { TEXT("UDefaultModularTestSuite") }, TEXT("")));
			AddParent(OutConfigs, *OpenClaimant, MakeEntry(*PartitionCompanion, {}, TEXT("")));

			FModularTestCompanionOwners OwnerByCompanion;
			FModularTestRunner::MergeSharedCompanionClaims(OutConfigs, ClaimOrder, MakeLoadedNames(OutConfigs), OwnerByCompanion);

			FModularTestRegistry& Registry = FModularTestRegistry::Get();
			const FString OwnerName = OwnerOf(OwnerByCompanion, *PartitionCompanion);
			Registry.AddDiscoveredTest(OwnerName, PartitionCompanion, USelfTest_BasicAssertions::StaticClass());
			Registry.AddDiscoveredTest(OwnerName, PartitionCompanion, USelfTest_NoMap::StaticClass());

			FModularTestResolvedNameCache NameCache;
			NameCache.AddResolvedName(FModularTestUnresolvedPluginRef(*PartitionCompanion), PartitionCompanion);

			const FModularTestRunParams Params;

			return FModularTestRunner::BuildBucketRegistrationPlans({ ScopedClaimant, OpenClaimant }, OutConfigs, NameCache, Params, OwnerByCompanion);
		};

		It(TEXT("runs every test once, giving each to the first claimant in caller order whose scope admits it"), [this, PartitionCompanion, ScopedClaimant, OpenClaimant, PartitionPlansForClaimOrder]()
		{
			ON_SCOPE_EXIT
			{
				FModularTestRegistry::Get().RemoveCompanion(PartitionCompanion);
			};

			TMap<FString, FModularTestConfig> Configs;
			const TArray<FModularTestBucketPlan> Plans = PartitionPlansForClaimOrder({ ScopedClaimant, OpenClaimant }, Configs);

			TEST_REQUIRE_EQUAL_INT(TEXT("Both claimants get a bucket per suite the companion declares"), Plans.Num(), 4);
			TEST_ASSERT_EQUAL_INT(TEXT("Each of the companion's tests claims exactly one slot"), CountAllPaths(Plans), 2);

			TEST_ASSERT_EQUAL_INT(TEXT("The scoped claimant asked first and takes the suite it named"), CountPathsContaining(Plans, ScopedClaimant, TEXT("SelfTest_BasicAssertions")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The scoped claimant does not reach outside its suite"), CountPathsContaining(Plans, ScopedClaimant, TEXT("SelfTest_NoMap")), 0);

			TEST_ASSERT_EQUAL_INT(TEXT("The unscoped claimant takes the remainder"), CountPathsContaining(Plans, OpenClaimant, TEXT("SelfTest_NoMap")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The unscoped claimant does not re-run what the scoped one took"), CountPathsContaining(Plans, OpenClaimant, TEXT("SelfTest_BasicAssertions")), 0);
		});

		// The band the pipeline actually assigns, not the arithmetic in isolation: keying it on the parent would split the slices.
		It(TEXT("bands both claimants' slices of one companion together even though the claimants sort apart"), [this, PartitionCompanion, ScopedClaimant, OpenClaimant, PartitionPlansForClaimOrder]()
		{
			ON_SCOPE_EXIT
			{
				FModularTestRegistry::Get().RemoveCompanion(PartitionCompanion);
			};

			TMap<FString, FModularTestConfig> Configs;
			const TArray<FModularTestBucketPlan> Plans = PartitionPlansForClaimOrder({ ScopedClaimant, OpenClaimant }, Configs);

			const FModularTestBucketPlan* ScopedPlan = FindPlanWithTests(Plans, ScopedClaimant);
			const FModularTestBucketPlan* OpenPlan = FindPlanWithTests(Plans, OpenClaimant);

			TEST_REQUIRE_TRUE(TEXT("Both claimants ended up with a slice to band"), ScopedPlan != nullptr && OpenPlan != nullptr);

			FModularTestResolvedNameCache NameCache;
			NameCache.AddResolvedName(FModularTestUnresolvedPluginRef(*PartitionCompanion), PartitionCompanion);

			TMap<FString, int32> NameToPriority;
			FModularTestRunner::AssignSortPriorities({ ScopedClaimant, OpenClaimant }, Configs, NameCache, NameToPriority);

			const int32* ScopedPriority = NameToPriority.Find(ScopedClaimant);
			const int32* OpenPriority = NameToPriority.Find(OpenClaimant);

			TEST_REQUIRE_TRUE(TEXT("Both claiming parents are in the sort graph"), ScopedPriority && OpenPriority);
			TEST_REQUIRE_TRUE(TEXT("They sort apart, so keying the band on them would show"), *ScopedPriority != *OpenPriority);

			TEST_ASSERT_EQUAL_INT(TEXT("Both slices of the companion share one dispatch band"), ScopedPlan->BandBase, OpenPlan->BandBase);
		});

		// Caller order, not the owner election: the unscoped claimant wins the election in both orderings.
		It(TEXT("gives the earlier-asking claimant first pick when the caller order is reversed"), [this, PartitionCompanion, ScopedClaimant, OpenClaimant, PartitionPlansForClaimOrder]()
		{
			ON_SCOPE_EXIT
			{
				FModularTestRegistry::Get().RemoveCompanion(PartitionCompanion);
			};

			TMap<FString, FModularTestConfig> Configs;
			const TArray<FModularTestBucketPlan> Plans = PartitionPlansForClaimOrder({ OpenClaimant, ScopedClaimant }, Configs);

			TEST_ASSERT_EQUAL_INT(TEXT("Still exactly one slot per test"), CountAllPaths(Plans), 2);

			TEST_ASSERT_EQUAL_INT(TEXT("Asking first, the unscoped claimant takes both"), CountPathsContaining(Plans, OpenClaimant, TEXT("SelfTest_BasicAssertions")) + CountPathsContaining(Plans, OpenClaimant, TEXT("SelfTest_NoMap")), 2);
			TEST_ASSERT_EQUAL_INT(TEXT("The scoped claimant asked second and is left with nothing"), CountPathsContaining(Plans, ScopedClaimant, TEXT("SelfTest_BasicAssertions")), 0);
		});

		It(TEXT("mirrors the owner's discovered classes onto a claimant that never discovered them"), [this, PartitionCompanion, ScopedClaimant, OpenClaimant]()
		{
			ON_SCOPE_EXIT
			{
				FModularTestRegistry::Get().RemoveCompanion(PartitionCompanion);
			};

			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, *ScopedClaimant, MakeEntry(*PartitionCompanion, {}, TEXT("")));
			AddParent(Configs, *OpenClaimant, MakeEntry(*PartitionCompanion, {}, TEXT("")));

			FModularTestCompanionOwners OwnerByCompanion;
			FModularTestRunner::MergeSharedCompanionClaims(Configs, { ScopedClaimant, OpenClaimant }, MakeLoadedNames(Configs), OwnerByCompanion);

			FModularTestRegistry& Registry = FModularTestRegistry::Get();
			const FString OwnerName = OwnerOf(OwnerByCompanion, *PartitionCompanion);
			const FString NonOwnerName = OwnerName == ScopedClaimant ? OpenClaimant : ScopedClaimant;
			Registry.AddDiscoveredTest(OwnerName, PartitionCompanion, USelfTest_BasicAssertions::StaticClass());

			TEST_REQUIRE_TRUE(TEXT("Only the owner discovered the companion"), Registry.FindRegistration(NonOwnerName) == nullptr);

			FModularTestRunner::MirrorOwnerRegistrationsToClaimants(OwnerByCompanion);

			const FModularTestRegistration* MirroredRegistration = Registry.FindRegistration(NonOwnerName);

			TEST_REQUIRE_TRUE(TEXT("The claimant now has a registration"), MirroredRegistration != nullptr);
			TEST_REQUIRE_EQUAL_INT(TEXT("It carries the owner's discovered class"), MirroredRegistration->TestClasses.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("Attributed to the companion it came from"), MirroredRegistration->TestClasses[0].TestCompanion, PartitionCompanion);
		});

		// Two refs onto one parent keep separate entries, because no single (Suites, TagFilter) pair can say
		// "USuiteX and [Smoke], or all of USuiteY". Each entry admits its own slice and the partition does the rest.
		It(TEXT("admits a test when any one of a parent's entries for the companion admits it"), [this, PartitionCompanion]()
		{
			const FString TwoEntryParent(TEXT("MTF_SelfTest_TwoEntryParent"));

			ON_SCOPE_EXIT
			{
				FModularTestRegistry::Get().RemoveCompanion(PartitionCompanion);
			};

			// Built the way production does: one parent config, two refs each narrowing it to their own slice.
			FModularTestConfig ResolvedConfig;
			ResolvedConfig.Entries.Add(MakeEntry(*PartitionCompanion, {}, TEXT("")));

			FModularTestConfigEntry TaggedSuiteScope = MakeEntry(TEXT("TaggedSuiteRef"), { TEXT("UDefaultModularTestSuite") }, TEXT("[Smoke]"));
			FModularTestConfigEntry OtherSuiteScope = MakeEntry(TEXT("OtherSuiteRef"), { TEXT("UTransientWorldTestSuite") }, TEXT(""));

			TMap<FString, FModularTestConfig> Configs;
			FModularTestRunner::AddScopedConfigForParent(Configs, TwoEntryParent, &TaggedSuiteScope, ResolvedConfig);
			FModularTestRunner::AddScopedConfigForParent(Configs, TwoEntryParent, &OtherSuiteScope, ResolvedConfig);

			const FModularTestConfig* TwoEntryConfig = Configs.Find(TwoEntryParent);
			TEST_ASSERT_TRUE(TEXT("The two refs really did leave two entries for one companion"), TwoEntryConfig && TwoEntryConfig->Entries.Num() == 2);

			FModularTestCompanionOwners OwnerByCompanion;
			FModularTestRunner::MergeSharedCompanionClaims(Configs, { TwoEntryParent }, MakeLoadedNames(Configs), OwnerByCompanion);

			FModularTestRegistry& Registry = FModularTestRegistry::Get();
			Registry.AddDiscoveredTest(TwoEntryParent, PartitionCompanion, USelfTest_BasicAssertions::StaticClass());
			Registry.AddDiscoveredTest(TwoEntryParent, PartitionCompanion, USelfTest_TagsMirroredAndPatternMatch::StaticClass());
			Registry.AddDiscoveredTest(TwoEntryParent, PartitionCompanion, USelfTest_NoMap::StaticClass());

			FModularTestResolvedNameCache NameCache;
			NameCache.AddResolvedName(FModularTestUnresolvedPluginRef(*PartitionCompanion), PartitionCompanion);

			const FModularTestRunParams Params;
			const TArray<FModularTestBucketPlan> Plans = FModularTestRunner::BuildBucketRegistrationPlans({ TwoEntryParent }, Configs, NameCache, Params, OwnerByCompanion);

			TEST_ASSERT_EQUAL_INT(TEXT("The scoped entry's suite contributes only its tagged test"), CountPathsContaining(Plans, TwoEntryParent, TEXT("SelfTest_BasicAssertions")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("Its untagged sibling in the same suite is excluded, as that entry asked"), CountPathsContaining(Plans, TwoEntryParent, TEXT("SelfTest_TagsMirroredAndPatternMatch")), 0);
			TEST_ASSERT_EQUAL_INT(TEXT("The other entry's suite runs, which first-entry-only would have dropped"), CountPathsContaining(Plans, TwoEntryParent, TEXT("SelfTest_NoMap")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("Each admitted test claims exactly one slot"), CountAllPaths(Plans), 2);
		});

		// A tag split is the only way two claimants both end up holding the same suite class, and each holds its own
		// suite instance, so that suite sets up and tears down once per claimant rather than once for the companion.
		It(TEXT("gives each claimant its own instance of a suite class a tag filter split between them"), [this, PartitionCompanion, ScopedClaimant, OpenClaimant]()
		{
			ON_SCOPE_EXIT
			{
				FModularTestRegistry::Get().RemoveCompanion(PartitionCompanion);
			};

			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, *ScopedClaimant, MakeEntry(*PartitionCompanion, {}, TEXT("[Smoke]")));
			AddParent(Configs, *OpenClaimant, MakeEntry(*PartitionCompanion, {}, TEXT("")));

			FModularTestCompanionOwners OwnerByCompanion;
			FModularTestRunner::MergeSharedCompanionClaims(Configs, { ScopedClaimant, OpenClaimant }, MakeLoadedNames(Configs), OwnerByCompanion);

			FModularTestRegistry& Registry = FModularTestRegistry::Get();
			const FString OwnerName = OwnerOf(OwnerByCompanion, *PartitionCompanion);
			Registry.AddDiscoveredTest(OwnerName, PartitionCompanion, USelfTest_BasicAssertions::StaticClass());
			Registry.AddDiscoveredTest(OwnerName, PartitionCompanion, USelfTest_TagsMirroredAndPatternMatch::StaticClass());

			FModularTestResolvedNameCache NameCache;
			NameCache.AddResolvedName(FModularTestUnresolvedPluginRef(*PartitionCompanion), PartitionCompanion);

			const FModularTestRunParams Params;
			const TArray<FModularTestBucketPlan> Plans = FModularTestRunner::BuildBucketRegistrationPlans({ ScopedClaimant, OpenClaimant }, Configs, NameCache, Params, OwnerByCompanion);

			const FModularTestBucketPlan* ScopedPlan = FindPlanWithTests(Plans, ScopedClaimant);
			const FModularTestBucketPlan* OpenPlan = FindPlanWithTests(Plans, OpenClaimant);

			TEST_REQUIRE_TRUE(TEXT("The tag filter really did split the suite between both claimants"), ScopedPlan != nullptr && OpenPlan != nullptr);
			TEST_REQUIRE_EQUAL_STRING(TEXT("Both slices are the same suite class"), ScopedPlan->Bucket->Suite->GetClass()->GetName(), OpenPlan->Bucket->Suite->GetClass()->GetName());

			TEST_ASSERT_EQUAL_INT(TEXT("Each of the companion's tests still claims exactly one slot"), CountAllPaths(Plans), 2);
			TEST_ASSERT_TRUE(TEXT("The two slices hold separate suite instances, so each runs its own setup and teardown"), ScopedPlan->Bucket->Suite.Get() != OpenPlan->Bucket->Suite.Get());
			TEST_ASSERT_EQUAL_INT(TEXT("They still share one dispatch band"), ScopedPlan->BandBase, OpenPlan->BandBase);
		});

		// The whole feature is "first claimant in CALLER order". Taking it from the config map would make that order luck.
		It(TEXT("takes claim order from the caller's request, not from the config map's iteration order"), [this]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("ZuluAsksFirst"), MakeEntry(TEXT("SharedTests"), {}, TEXT("")));
			AddParent(Configs, TEXT("AlphaAsksSecond"), MakeEntry(TEXT("SharedTests"), {}, TEXT("")));

			TArray<FString> MapOrder;
			Configs.GetKeys(MapOrder);

			const TArray<FString> CallerOrder = { TEXT("AlphaAsksSecond"), TEXT("ZuluAsksFirst") };

			TEST_REQUIRE_TRUE(TEXT("The map really does disagree with the caller, so the two sources are distinguishable"), MapOrder != CallerOrder);

			const TArray<FString> Ordered = FModularTestRunner::OrderClaimingParents(Configs, CallerOrder);

			TEST_REQUIRE_EQUAL_INT(TEXT("Every configured parent is claimed"), Ordered.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("The caller's first ref picks first"), Ordered[0], TEXT("AlphaAsksSecond"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The caller's second ref picks second"), Ordered[1], TEXT("ZuluAsksFirst"));
		});

		// The claim step as discovery runs it, so the order a run really claims in is pinned, not just the ordering rule.
		It(TEXT("claims in the caller's order when discovery merges, even though the map disagrees"), [this]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("ZuluAsksSecond"), MakeEntry(TEXT("SharedTests"), {}, TEXT("")));
			AddParent(Configs, TEXT("AlphaAsksFirst"), MakeEntry(TEXT("SharedTests"), {}, TEXT("")));

			TArray<FString> MapOrder;
			Configs.GetKeys(MapOrder);

			const TArray<FString> CallerOrder = { TEXT("AlphaAsksFirst"), TEXT("ZuluAsksSecond") };

			TEST_REQUIRE_TRUE(TEXT("The map really does disagree with the caller"), MapOrder != CallerOrder);

			FModularTestCompanionOwners OwnerByCompanion;
			FModularTestRunner::MergeSharedCompanionClaimsInCallerOrder(Configs, CallerOrder, MakeLoadedNames(Configs), OwnerByCompanion);

			const FModularTestCompanionOwner* Ownership = OwnerByCompanion.Find(TEXT("SharedTests"));

			TEST_REQUIRE_TRUE(TEXT("The companion is claimed"), Ownership != nullptr);
			TEST_REQUIRE_EQUAL_INT(TEXT("Both parents claim it"), Ownership->ClaimantsInClaimOrder.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("The caller's first ref gets first pick"), Ownership->ClaimantsInClaimOrder[0], TEXT("AlphaAsksFirst"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The caller's second ref gets what is left"), Ownership->ClaimantsInClaimOrder[1], TEXT("ZuluAsksSecond"));
		});

		It(TEXT("queues a parent the caller never named behind every parent it did"), [this]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("DependencyExpandedParent"), MakeEntry(TEXT("SharedTests"), {}, TEXT("")));
			AddParent(Configs, TEXT("NamedParent"), MakeEntry(TEXT("SharedTests"), {}, TEXT("")));

			const TArray<FString> Ordered = FModularTestRunner::OrderClaimingParents(Configs, { TEXT("NamedParent") });

			TEST_REQUIRE_EQUAL_INT(TEXT("Both parents claim"), Ordered.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("The named parent picks first"), Ordered[0], TEXT("NamedParent"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The dependency-expanded parent takes what is left"), Ordered[1], TEXT("DependencyExpandedParent"));
		});

		It(TEXT("ignores a caller ref that resolved to no config"), [this]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("NamedParent"), MakeEntry(TEXT("SharedTests"), {}, TEXT("")));

			const TArray<FString> Ordered = FModularTestRunner::OrderClaimingParents(Configs, { TEXT("ParentThatFailedToResolve"), TEXT("NamedParent") });

			TEST_REQUIRE_EQUAL_INT(TEXT("Only the configured parent claims"), Ordered.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("And it is the one with a config"), Ordered[0], TEXT("NamedParent"));
		});

		// Splitting a companion across buckets must not let a dependent run against a prerequisite that is only half-executed.
		It(TEXT("keeps every slice of a companion in bands before its dependent, so a prerequisite is never observed half-run"), [this]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("ScopedClaimant"), MakeEntry(TEXT("PrereqTests"), { TEXT("USuiteX") }, TEXT("")));
			AddParent(Configs, TEXT("OpenClaimant"), MakeEntry(TEXT("PrereqTests"), {}, TEXT("")));
			AddParent(Configs, TEXT("DependentHarness"), MakeEntry(TEXT("PrereqTests"), {}, TEXT("")));

			FModularTestConfigEntry DependentEntry = MakeEntry(TEXT("DependentTests"), {}, TEXT(""));
			DependentEntry.DependsOnCompanion = FModularTestUnresolvedPluginRef(TEXT("PrereqTests"));
			AddParent(Configs, TEXT("DependentHarness"), MoveTemp(DependentEntry));

			FModularTestResolvedNameCache NameCache;
			NameCache.AddResolvedName(FModularTestUnresolvedPluginRef(TEXT("PrereqTests")), TEXT("PrereqTests"));
			NameCache.AddResolvedName(FModularTestUnresolvedPluginRef(TEXT("DependentTests")), TEXT("DependentTests"));

			// Seeded dependent-first so both claimants sort after it: that is what makes a parent-keyed band observably wrong.
			const TArray<FString> Seeds = { TEXT("DependentHarness"), TEXT("ScopedClaimant"), TEXT("OpenClaimant") };
			TMap<FString, int32> NameToPriority;
			FModularTestRunner::AssignSortPriorities(Seeds, Configs, NameCache, NameToPriority);

			const int32* PrereqPriority = NameToPriority.Find(TEXT("PrereqTests"));
			const int32* DependentPriority = NameToPriority.Find(TEXT("DependentTests"));
			const int32* ScopedClaimantPriority = NameToPriority.Find(TEXT("ScopedClaimant"));
			const int32* OpenClaimantPriority = NameToPriority.Find(TEXT("OpenClaimant"));

			TEST_REQUIRE_TRUE(TEXT("Every name got a priority"), PrereqPriority && DependentPriority && ScopedClaimantPriority && OpenClaimantPriority);
			TEST_REQUIRE_TRUE(TEXT("The two claimants really do sort differently"), *ScopedClaimantPriority != *OpenClaimantPriority);

			const int32 PrereqLastBand = FModularTestRunner::ComputeBucketBandBase(*PrereqPriority, 1);
			const int32 DependentFirstBand = FModularTestRunner::ComputeBucketBandBase(*DependentPriority, 0);

			// Phase offsets stay inside a band, so a strictly lower last band means the dependent cannot interleave.
			TEST_ASSERT_LT_INT(TEXT("Every band the prerequisite can occupy precedes the dependent's first"), PrereqLastBand, DependentFirstBand);

			TEST_ASSERT_LT_INT(TEXT("A band keyed on the scoped claimant would let the dependent run first"), DependentFirstBand, FModularTestRunner::ComputeBucketBandBase(*ScopedClaimantPriority, 0));
			TEST_ASSERT_LT_INT(TEXT("A band keyed on the unscoped claimant would too"), DependentFirstBand, FModularTestRunner::ComputeBucketBandBase(*OpenClaimantPriority, 0));
		});
	});

	Describe(TEXT("Sibling companion slices"), [this]()
	{
		const FString SliceCompanion(TEXT("MTF_SelfTest_SliceCompanion"));
		const FString SlicedClaimant(TEXT("MTF_SelfTest_SlicedClaimant"));
		const FString OpenSliceClaimant(TEXT("MTF_SelfTest_OpenSliceClaimant"));

		// Only the elected owner discovers the companion, exactly as production does; the seam has to mirror its classes on.
		auto PlansForSliceClaimOrder = [SliceCompanion](TMap<FString, FModularTestConfig>& InOutConfigs, const TArray<FString>& ClaimOrder, const TArray<FString>& PluginNames)
		{
			FModularTestCompanionOwners OwnerByCompanion;
			FModularTestRunner::MergeSharedCompanionClaims(InOutConfigs, ClaimOrder, MakeLoadedNames(InOutConfigs), OwnerByCompanion);

			FModularTestRegistry& Registry = FModularTestRegistry::Get();
			const FString OwnerName = OwnerOf(OwnerByCompanion, *SliceCompanion);
			Registry.AddDiscoveredTest(OwnerName, SliceCompanion, USelfTest_BasicAssertions::StaticClass());
			Registry.AddDiscoveredTest(OwnerName, SliceCompanion, USelfTest_TagsMirroredAndPatternMatch::StaticClass());
			Registry.AddDiscoveredTest(OwnerName, SliceCompanion, USelfTest_NoMap::StaticClass());

			FModularTestResolvedNameCache NameCache;
			NameCache.AddResolvedName(FModularTestUnresolvedPluginRef(*SliceCompanion), SliceCompanion);

			const FModularTestRunParams Params;

			return FModularTestRunner::BuildBucketRegistrationPlans(PluginNames, InOutConfigs, NameCache, Params, OwnerByCompanion);
		};

		// The sliced claimant's two entries together admit everything the open claimant does, so every test is contested.
		auto MakeOverlappingSliceConfigs = [SliceCompanion, SlicedClaimant, OpenSliceClaimant]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, *SlicedClaimant, MakeEntry(*SliceCompanion, { TEXT("UDefaultModularTestSuite") }, TEXT("[Smoke]")));
			AddParent(Configs, *SlicedClaimant, MakeEntry(*SliceCompanion, { TEXT("UTransientWorldTestSuite") }, TEXT("")));
			AddParent(Configs, *OpenSliceClaimant, MakeEntry(*SliceCompanion, {}, TEXT("")));

			return Configs;
		};

		It(TEXT("gives each of two disjoint sibling slices the tests of the suite it named"), [this, SliceCompanion, PlansForSliceClaimOrder]()
		{
			ON_SCOPE_EXIT
			{
				FModularTestRegistry::Get().RemoveCompanion(SliceCompanion);
			};

			const FString DisjointParent(TEXT("MTF_SelfTest_DisjointSliceParent"));

			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, *DisjointParent, MakeEntry(*SliceCompanion, { TEXT("UDefaultModularTestSuite") }, TEXT("")));
			AddParent(Configs, *DisjointParent, MakeEntry(*SliceCompanion, { TEXT("UTransientWorldTestSuite") }, TEXT("")));

			const TArray<FModularTestBucketPlan> Plans = PlansForSliceClaimOrder(Configs, { DisjointParent }, { DisjointParent });

			TEST_ASSERT_EQUAL_INT(TEXT("The first slice's suite contributes its tagged test"), CountPathsContaining(Plans, DisjointParent, TEXT("SelfTest_BasicAssertions")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("And its untagged sibling, since that slice named no tag filter"), CountPathsContaining(Plans, DisjointParent, TEXT("SelfTest_TagsMirroredAndPatternMatch")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The second slice's suite contributes the test a first-slice-only lookup would drop"), CountPathsContaining(Plans, DisjointParent, TEXT("SelfTest_NoMap")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The total is the union of the two slices, each test counted once"), CountAllPaths(Plans), 3);
		});

		It(TEXT("gives a contested test to the earlier-claiming slice and registers it once"), [this, SliceCompanion, SlicedClaimant, OpenSliceClaimant, PlansForSliceClaimOrder, MakeOverlappingSliceConfigs]()
		{
			ON_SCOPE_EXIT
			{
				FModularTestRegistry::Get().RemoveCompanion(SliceCompanion);
			};

			TMap<FString, FModularTestConfig> Configs = MakeOverlappingSliceConfigs();
			const TArray<FModularTestBucketPlan> Plans = PlansForSliceClaimOrder(Configs, { SlicedClaimant, OpenSliceClaimant }, { SlicedClaimant, OpenSliceClaimant });

			TEST_ASSERT_EQUAL_INT(TEXT("The tagged slice asked first and takes the test both admit"), CountPathsContaining(Plans, SlicedClaimant, TEXT("SelfTest_BasicAssertions")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("Its sibling slice takes the test in the other suite"), CountPathsContaining(Plans, SlicedClaimant, TEXT("SelfTest_NoMap")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("Neither slice reaches the untagged test in the tagged suite"), CountPathsContaining(Plans, SlicedClaimant, TEXT("SelfTest_TagsMirroredAndPatternMatch")), 0);

			TEST_ASSERT_EQUAL_INT(TEXT("The open claimant is left exactly what the slices did not take"), CountPathsContaining(Plans, OpenSliceClaimant, TEXT("SelfTest_TagsMirroredAndPatternMatch")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("It does not re-run the contested test"), CountPathsContaining(Plans, OpenSliceClaimant, TEXT("SelfTest_BasicAssertions")), 0);
			TEST_ASSERT_EQUAL_INT(TEXT("Nor the one the sibling slice took"), CountPathsContaining(Plans, OpenSliceClaimant, TEXT("SelfTest_NoMap")), 0);

			TEST_ASSERT_EQUAL_INT(TEXT("Every test claims exactly one slot"), CountAllPaths(Plans), 3);
		});

		// Same configs, reversed claim order: if the split were a property of the scopes rather than of who asked first, nothing would move.
		It(TEXT("moves the contested tests to the other slice when the claim order is reversed"), [this, SliceCompanion, SlicedClaimant, OpenSliceClaimant, PlansForSliceClaimOrder, MakeOverlappingSliceConfigs]()
		{
			ON_SCOPE_EXIT
			{
				FModularTestRegistry::Get().RemoveCompanion(SliceCompanion);
			};

			TMap<FString, FModularTestConfig> Configs = MakeOverlappingSliceConfigs();
			const TArray<FModularTestBucketPlan> Plans = PlansForSliceClaimOrder(Configs, { OpenSliceClaimant, SlicedClaimant }, { SlicedClaimant, OpenSliceClaimant });

			TEST_ASSERT_EQUAL_INT(TEXT("Asking first, the open claimant takes the contested test"), CountPathsContaining(Plans, OpenSliceClaimant, TEXT("SelfTest_BasicAssertions")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("And the one the other suite's slice held before"), CountPathsContaining(Plans, OpenSliceClaimant, TEXT("SelfTest_NoMap")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("And the one it already held"), CountPathsContaining(Plans, OpenSliceClaimant, TEXT("SelfTest_TagsMirroredAndPatternMatch")), 1);

			TEST_ASSERT_EQUAL_INT(TEXT("The tagged slice asked second and is left with nothing"), CountPathsContaining(Plans, SlicedClaimant, TEXT("SelfTest_BasicAssertions")), 0);
			TEST_ASSERT_EQUAL_INT(TEXT("So is its sibling slice"), CountPathsContaining(Plans, SlicedClaimant, TEXT("SelfTest_NoMap")), 0);

			TEST_ASSERT_EQUAL_INT(TEXT("Every test still claims exactly one slot"), CountAllPaths(Plans), 3);
		});

		// A slice that ends up claiming nothing is legitimate: it must register no bucket rather than an empty lifecycle.
		It(TEXT("leaves a slice shadowed by earlier ones holding no bucket"), [this, SliceCompanion, PlansForSliceClaimOrder]()
		{
			ON_SCOPE_EXIT
			{
				FModularTestRegistry::Get().RemoveCompanion(SliceCompanion);
			};

			const FString WideClaimant(TEXT("MTF_SelfTest_WideSliceClaimant"));
			const FString ShadowedClaimant(TEXT("MTF_SelfTest_ShadowedSliceClaimant"));

			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, *WideClaimant, MakeEntry(*SliceCompanion, { TEXT("UDefaultModularTestSuite") }, TEXT("")));
			AddParent(Configs, *WideClaimant, MakeEntry(*SliceCompanion, { TEXT("UTransientWorldTestSuite") }, TEXT("")));
			AddParent(Configs, *ShadowedClaimant, MakeEntry(*SliceCompanion, { TEXT("UDefaultModularTestSuite") }, TEXT("[Smoke]")));

			const TArray<FModularTestBucketPlan> Plans = PlansForSliceClaimOrder(Configs, { WideClaimant, ShadowedClaimant }, { WideClaimant, ShadowedClaimant });

			TEST_ASSERT_EQUAL_INT(TEXT("The two earlier slices cover the companion between them"), CountAllPaths(Plans), 3);
			TEST_ASSERT_EQUAL_INT(TEXT("The earlier slice keeps the test the shadowed one also admits"), CountPathsContaining(Plans, WideClaimant, TEXT("SelfTest_BasicAssertions")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The shadowed slice takes none of it"), CountPathsContaining(Plans, ShadowedClaimant, TEXT("SelfTest_BasicAssertions")), 0);
			TEST_ASSERT_TRUE(TEXT("So it registers no bucket at all"), FindPlanWithTests(Plans, ShadowedClaimant) == nullptr);
		});

		It(TEXT("registers each test once when three overlapping slices admit it"), [this, SliceCompanion, PlansForSliceClaimOrder]()
		{
			ON_SCOPE_EXIT
			{
				FModularTestRegistry::Get().RemoveCompanion(SliceCompanion);
			};

			const FString ThreeSliceParent(TEXT("MTF_SelfTest_ThreeSliceParent"));

			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, *ThreeSliceParent, MakeEntry(*SliceCompanion, { TEXT("UDefaultModularTestSuite") }, TEXT("[Smoke]")));
			AddParent(Configs, *ThreeSliceParent, MakeEntry(*SliceCompanion, { TEXT("UDefaultModularTestSuite") }, TEXT("")));
			AddParent(Configs, *ThreeSliceParent, MakeEntry(*SliceCompanion, {}, TEXT("")));

			const TArray<FModularTestBucketPlan> Plans = PlansForSliceClaimOrder(Configs, { ThreeSliceParent }, { ThreeSliceParent });

			TEST_ASSERT_EQUAL_INT(TEXT("The test all three slices admit runs once"), CountPathsContaining(Plans, ThreeSliceParent, TEXT("SelfTest_BasicAssertions")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The test two of them admit runs once"), CountPathsContaining(Plans, ThreeSliceParent, TEXT("SelfTest_TagsMirroredAndPatternMatch")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The test only the widest admits runs once"), CountPathsContaining(Plans, ThreeSliceParent, TEXT("SelfTest_NoMap")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("And the overlap added nothing beyond them"), CountAllPaths(Plans), 3);
		});
	});

	Describe(TEXT("Shared companion claim retention"), [this]()
	{
		auto MakeOrderingConfigs = []()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("ClaimerPlugin"), MakeEntry(TEXT("ClaimedPlugin"), {}, TEXT("")));
			AddParent(Configs, TEXT("ClaimedPlugin"), MakeEntry(TEXT("ClaimedPlugin"), {}, TEXT("")));
			AddParent(Configs, TEXT("ThirdPlugin"), MakeEntry(TEXT("ThirdTests"), {}, TEXT("")));

			return Configs;
		};

		auto MakeOrderingNameCache = []()
		{
			FModularTestResolvedNameCache NameCache;
			NameCache.AddResolvedName(FModularTestUnresolvedPluginRef(TEXT("ClaimedPlugin")), TEXT("ClaimedPlugin"));
			NameCache.AddResolvedName(FModularTestUnresolvedPluginRef(TEXT("ThirdTests")), TEXT("ThirdTests"));

			return NameCache;
		};

		const TArray<FString> RequestedOrder = { TEXT("ClaimerPlugin"), TEXT("ClaimedPlugin"), TEXT("ThirdPlugin") };

		It(TEXT("elects the self-claiming plugin as owner and leaves the losing claimant's entry in place"), [this, MakeOrderingConfigs, RequestedOrder]()
		{
			TMap<FString, FModularTestConfig> Configs = MakeOrderingConfigs();
			FModularTestCompanionOwners OwnerByCompanion;

			FModularTestRunner::MergeSharedCompanionClaims(Configs, RequestedOrder, MakeLoadedNames(Configs), OwnerByCompanion);

			const FString ClaimedRef(TEXT("ClaimedPlugin"));

			TEST_ASSERT_EQUAL_STRING(TEXT("Exactly one parent discovers the claimed plugin"), OwnerOf(OwnerByCompanion, *ClaimedRef), TEXT("ClaimedPlugin"));
			TEST_ASSERT_TRUE(TEXT("The gated-out claimant keeps its entry so the sort edge survives"), FindEntry(Configs, TEXT("ClaimerPlugin"), TEXT("ClaimedPlugin")) != nullptr);
		});

		// Stripping the losing claimant's entry would delete the claimer -> claimed edge the post-order sort walks.
		It(TEXT("retains the losing claimant's entry so the claimed plugin keeps its lower sort priority"), [this, MakeOrderingConfigs, MakeOrderingNameCache, RequestedOrder]()
		{
			TMap<FString, FModularTestConfig> Configs = MakeOrderingConfigs();
			FModularTestCompanionOwners OwnerByCompanion;

			FModularTestRunner::MergeSharedCompanionClaims(Configs, RequestedOrder, MakeLoadedNames(Configs), OwnerByCompanion);

			const FModularTestResolvedNameCache NameCache = MakeOrderingNameCache();
			TMap<FString, int32> NameToPriority;
			FModularTestRunner::AssignSortPriorities(RequestedOrder, Configs, NameCache, NameToPriority);

			const int32* ClaimedPriority = NameToPriority.Find(TEXT("ClaimedPlugin"));
			const int32* ClaimerPriority = NameToPriority.Find(TEXT("ClaimerPlugin"));
			const int32* ThirdPriority = NameToPriority.Find(TEXT("ThirdPlugin"));

			TEST_REQUIRE_TRUE(TEXT("Claimed plugin got a priority"), ClaimedPriority != nullptr);
			TEST_REQUIRE_TRUE(TEXT("Claimer plugin got a priority"), ClaimerPriority != nullptr);
			TEST_REQUIRE_TRUE(TEXT("Third plugin got a priority"), ThirdPriority != nullptr);

			TEST_ASSERT_LT_INT(TEXT("Claimed plugin runs before the parent that claims it"), *ClaimedPriority, *ClaimerPriority);
			TEST_ASSERT_LT_INT(TEXT("Third plugin runs last"), *ClaimerPriority, *ThirdPriority);
		});
	});

	Describe(TEXT("Shared companion discovery gate"), [this]()
	{
		// Both parents claim only SharedTests, so the losing claimant contributes no discovery pair at all.
		auto MakePureDuplicateConfigs = []()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("AlphaParent"), MakeEntry(TEXT("SharedTests"), { TEXT("UNarrowSuite") }, TEXT("")));
			AddParent(Configs, TEXT("ZuluParent"), MakeEntry(TEXT("SharedTests"), {}, TEXT("")));

			return Configs;
		};

		auto MakeLoadedCompanionNames = []()
		{
			TMap<FModularTestUnresolvedPluginRef, FString> LoadedCompanionNames;
			LoadedCompanionNames.Add(FModularTestUnresolvedPluginRef(TEXT("SharedTests")), TEXT("SharedTests"));

			return LoadedCompanionNames;
		};

		const TArray<FString> ClaimingParents = { TEXT("AlphaParent"), TEXT("ZuluParent") };

		It(TEXT("yields one discovery pair for a companion two parents claim"), [this, MakePureDuplicateConfigs, MakeLoadedCompanionNames, ClaimingParents]()
		{
			TMap<FString, FModularTestConfig> Configs = MakePureDuplicateConfigs();
			FModularTestCompanionOwners OwnerByCompanion;

			FModularTestRunner::MergeSharedCompanionClaims(Configs, ClaimingParents, MakeLoadedNames(Configs), OwnerByCompanion);

			TArray<FString> DiscoveryParents;
			const TMultiMap<FString, FString> DiscoveryPairs = FModularTestRunner::BuildDiscoveryPairs(Configs, MakeLoadedCompanionNames(), OwnerByCompanion, DiscoveryParents);

			TArray<FString> PairedParents;
			DiscoveryPairs.GenerateKeyArray(PairedParents);

			TEST_ASSERT_EQUAL_INT(TEXT("Companion is discovered exactly once"), DiscoveryPairs.Num(), 1);
			TEST_REQUIRE_EQUAL_INT(TEXT("Exactly one parent discovers it"), PairedParents.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The owner is the discovering parent"), PairedParents[0], TEXT("ZuluParent"));
		});

		// A parent listed once per owned companion instead of once per parent is registered that many times over.
		It(TEXT("lists a parent owning two companions exactly once"), [this]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("TwoCompanionParent"), MakeEntry(TEXT("FirstTests"), {}, TEXT("")));
			AddParent(Configs, TEXT("TwoCompanionParent"), MakeEntry(TEXT("SecondTests"), {}, TEXT("")));

			TMap<FModularTestUnresolvedPluginRef, FString> LoadedCompanionNames;
			LoadedCompanionNames.Add(FModularTestUnresolvedPluginRef(TEXT("FirstTests")), TEXT("FirstTests"));
			LoadedCompanionNames.Add(FModularTestUnresolvedPluginRef(TEXT("SecondTests")), TEXT("SecondTests"));

			FModularTestCompanionOwners OwnerByCompanion;
			const TArray<FString> ClaimingParents = { TEXT("TwoCompanionParent") };

			FModularTestRunner::MergeSharedCompanionClaims(Configs, ClaimingParents, MakeLoadedNames(Configs), OwnerByCompanion);

			TArray<FString> DiscoveryParents;
			const TMultiMap<FString, FString> DiscoveryPairs = FModularTestRunner::BuildDiscoveryPairs(Configs, LoadedCompanionNames, OwnerByCompanion, DiscoveryParents);

			TEST_ASSERT_EQUAL_INT(TEXT("Both companions are discovered"), DiscoveryPairs.Num(), 2);
			TEST_ASSERT_EQUAL_INT(TEXT("The parent is listed once, not once per companion"), DiscoveryParents.Num(), 1);
		});

		// A claimant that loses its only companion must still reach the registered-parent records, or unmount frees a companion it needs.
		It(TEXT("shields a shared companion from unmount when a claimant lost every discovery pair"), [this, MakePureDuplicateConfigs, MakeLoadedCompanionNames, ClaimingParents]()
		{
			TMap<FString, FModularTestConfig> Configs = MakePureDuplicateConfigs();
			FModularTestCompanionOwners OwnerByCompanion;

			FModularTestRunner::MergeSharedCompanionClaims(Configs, ClaimingParents, MakeLoadedNames(Configs), OwnerByCompanion);

			TArray<FString> PluginNames;
			FModularTestRunner::BuildDiscoveryPairs(Configs, MakeLoadedCompanionNames(), OwnerByCompanion, PluginNames);

			const TArray<FModularTestUnresolvedPluginRef> CallerRefs = { FModularTestUnresolvedPluginRef(TEXT("AlphaParent")), FModularTestUnresolvedPluginRef(TEXT("ZuluParent")) };
			const TArray<FModularTestRegisteredParentRecord> Records = FModularTestRunner::BuildRegisteredParentRecords(PluginNames, CallerRefs, [](const FString&) { return FString(); });

			const TArray<FModularTestUnresolvedPluginRef> ActiveCompanions = { FModularTestUnresolvedPluginRef(TEXT("SharedTests")) };
			const TArray<FModularTestUnresolvedPluginRef> Targets = { FModularTestUnresolvedPluginRef(TEXT("ZuluParent")) };

			const FModularTestUnmountPlan Plan = FModularTestRunner::ComputeUnmountPlan(Targets, Records, Configs, ActiveCompanions,
				[](const FModularTestUnresolvedPluginRef&)
				{
					FModularTestUnmountPluginFacts Facts;
					Facts.bKnown = true;
					Facts.bExplicitlyLoaded = true;

					return Facts;
				});

			TEST_ASSERT_TRUE(TEXT("The gated-out claimant still has a registered-parent record"), Records.ContainsByPredicate([](const FModularTestRegisteredParentRecord& Record) { return Record.ParentName == TEXT("AlphaParent"); }));
			TEST_ASSERT_TRUE(TEXT("Shared companion is not dropped while the other claimant remains"), Plan.DroppableCompanions.IsEmpty());
			TEST_REQUIRE_EQUAL_INT(TEXT("One parent result"), Plan.ParentResults.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("Owner still unmounts"), Plan.ParentResults[0].Outcome == EModularTestUnmountOutcome::Unmounted);
		});

		// A claimant that lost the election never discovered the companion, so blaming it drops it and frees the companion it still holds.
		It(TEXT("blames only the elected owner when a shared companion fails discovery"), [this, MakePureDuplicateConfigs, ClaimingParents]()
		{
			TMap<FString, FModularTestConfig> Configs = MakePureDuplicateConfigs();
			FModularTestCompanionOwners OwnerByCompanion;

			FModularTestRunner::MergeSharedCompanionClaims(Configs, ClaimingParents, MakeLoadedNames(Configs), OwnerByCompanion);

			TEST_REQUIRE_EQUAL_STRING(TEXT("ZuluParent won the owner election"), OwnerOf(OwnerByCompanion, TEXT("SharedTests")), TEXT("ZuluParent"));

			const TSet<FString> FailedCompanions = { TEXT("SharedTests") };
			const TSet<FString> Blamed = FModularTestRunner::CollectParentsBlamedForFailedCompanions(Configs, FailedCompanions, OwnerByCompanion, ResolveRefAsName);

			TEST_ASSERT_TRUE(TEXT("The owner is blamed for the companion it discovered"), Blamed.Contains(TEXT("ZuluParent")));
			TEST_ASSERT_FALSE(TEXT("The gated-out claimant is not blamed"), Blamed.Contains(TEXT("AlphaParent")));
		});

		// Blame follows the companion a parent owns, not every companion it names, or one clean companion costs it the others it claims.
		It(TEXT("does not blame a parent for a failed companion another parent owns"), [this]()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("AlphaParent"), MakeEntry(TEXT("OwnTests"), {}, TEXT("")));
			AddParent(Configs, TEXT("AlphaParent"), MakeEntry(TEXT("SharedTests"), { TEXT("UNarrowSuite") }, TEXT("")));
			AddParent(Configs, TEXT("ZuluParent"), MakeEntry(TEXT("SharedTests"), {}, TEXT("")));

			FModularTestCompanionOwners OwnerByCompanion;
			const TArray<FString> BothParents = { TEXT("AlphaParent"), TEXT("ZuluParent") };

			FModularTestRunner::MergeSharedCompanionClaims(Configs, BothParents, MakeLoadedNames(Configs), OwnerByCompanion);

			TEST_REQUIRE_EQUAL_STRING(TEXT("AlphaParent owns its own companion"), OwnerOf(OwnerByCompanion, TEXT("OwnTests")), TEXT("AlphaParent"));
			TEST_REQUIRE_EQUAL_STRING(TEXT("ZuluParent owns the shared companion"), OwnerOf(OwnerByCompanion, TEXT("SharedTests")), TEXT("ZuluParent"));

			const TSet<FString> FailedCompanions = { TEXT("SharedTests") };
			const TSet<FString> Blamed = FModularTestRunner::CollectParentsBlamedForFailedCompanions(Configs, FailedCompanions, OwnerByCompanion, ResolveRefAsName);

			TEST_ASSERT_FALSE(TEXT("A parent owning a healthy companion escapes blame for one it only claims"), Blamed.Contains(TEXT("AlphaParent")));
			TEST_ASSERT_TRUE(TEXT("The failed companion's owner is still blamed"), Blamed.Contains(TEXT("ZuluParent")));
		});

		It(TEXT("blames nobody when no companion failed discovery"), [this, MakePureDuplicateConfigs, ClaimingParents]()
		{
			TMap<FString, FModularTestConfig> Configs = MakePureDuplicateConfigs();
			FModularTestCompanionOwners OwnerByCompanion;

			FModularTestRunner::MergeSharedCompanionClaims(Configs, ClaimingParents, MakeLoadedNames(Configs), OwnerByCompanion);

			const TSet<FString> Blamed = FModularTestRunner::CollectParentsBlamedForFailedCompanions(Configs, TSet<FString>(), OwnerByCompanion, ResolveRefAsName);

			TEST_ASSERT_EQUAL_INT(TEXT("No parent is blamed"), Blamed.Num(), 0);
		});
	});

	Describe(TEXT("Companion failure reason phases"), [this]()
	{
		LatentIt(TEXT("a successful mount clears a failure the mount phase itself recorded earlier"), [this](TFunction<void()> Done)
		{
			const FString ProbeRef = TEXT("MTFFailThenSucceedProbe");

			// The refusal is the point of the test, and the mount layer reports it at Error.
			AddExpectedError(TEXT("probe refused on the first attempt"), 1);

			// Cleanup is RAII and captured by BOTH callbacks, so it still runs if an assertion returns early from the
			// first one: a scope guard in the inner callback alone would leak a dangling resolver and never call Done.
			TSharedRef<FMTFScriptedMountProbe> Probe = MakeShared<FMTFScriptedMountProbe>(ProbeRef, 1, Done);

			const TArray<FModularTestUnresolvedPluginRef> Companions = { FModularTestUnresolvedPluginRef(ProbeRef) };

			UE::MTF::MountTestCompanions(Companions, [this, ProbeRef, Companions, Probe](TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>> FirstLoaded) mutable
			{
				FString AfterFailure;
				TEST_REQUIRE_TRUE(TEXT("The refused mount recorded a failure"), UE::MTF::FindCompanionFailureReason(ProbeRef, AfterFailure));

				// Second attempt succeeds. The removal is gated on this phase having armed the ref, so if the gate
				// ever stops arming, the stale failure survives and the companion stays misclassified.
				UE::MTF::MountTestCompanions(Companions, [this, ProbeRef, Probe](TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>> SecondLoaded) mutable
				{
					TEST_ASSERT_EQUAL_INT(TEXT("The second attempt mounted"), SecondLoaded.Num(), 1);

					FString Surviving;
					TEST_ASSERT_FALSE(TEXT("The mount-phase failure it recorded is gone"), UE::MTF::FindCompanionFailureReason(ProbeRef, Surviving));
				});
			});
		});

		LatentIt(TEXT("a non-mount write takes ownership back, so a later mount keeps it"), [this](TFunction<void()> Done)
		{
			const FString ProbeRef = TEXT("MTFOwnershipProbe");
			const FString ScopeReason = TEXT("the requested scope selected none of the entries offered");

			AddExpectedError(TEXT("probe refused on the first attempt"), 1);

			TSharedRef<FMTFScriptedMountProbe> Probe = MakeShared<FMTFScriptedMountProbe>(ProbeRef, 1, Done);

			const TArray<FModularTestUnresolvedPluginRef> Companions = { FModularTestUnresolvedPluginRef(ProbeRef) };

			// A real refused mount, so the ref is genuinely mount-owned rather than owned by a stand-in write.
			UE::MTF::MountTestCompanions(Companions, [this, ProbeRef, ScopeReason, Companions, Probe](TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>> FirstLoaded) mutable
			{
				FString MountReason;
				TEST_REQUIRE_TRUE(TEXT("The refused mount owns the reason"), UE::MTF::FindCompanionFailureReason(ProbeRef, MountReason));

				// A non-mount writer overwrites it, which must hand ownership back.
				UE::MTF::RecordCompanionFailureReason(ProbeRef, ScopeReason);

				UE::MTF::MountTestCompanions(Companions, [this, ProbeRef, ScopeReason, Probe](TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>> SecondLoaded) mutable
				{
					TEST_ASSERT_EQUAL_INT(TEXT("The second attempt mounted"), SecondLoaded.Num(), 1);

					FString Surviving;
					TEST_REQUIRE_TRUE(TEXT("The mount no longer owned the reason, so it did not clear it"), UE::MTF::FindCompanionFailureReason(ProbeRef, Surviving));
					TEST_ASSERT_EQUAL_STRING(TEXT("And the surviving text is the non-mount writer's"), Surviving, ScopeReason);
				});
			});
		});

		LatentIt(TEXT("a successful mount keeps a config-phase failure recorded against the same ref"), [this](TFunction<void()> Done)
		{
			const FString ProbeRef = TEXT("MTFConfigPhaseProbe");

			TSharedRef<FMTFScriptedMountProbe> Probe = MakeShared<FMTFScriptedMountProbe>(ProbeRef, 0, Done);

			// Config-phase writers key this map on the requested plugin, mount-phase writers on the companion, so one
			// ref can carry both. Mounting refutes "could not be hosted", never "the requested scope selected nothing".
			const FString PlantedReason = TEXT("the requested scope selected none of the entries offered");
			UE::MTF::RecordCompanionFailureReason(ProbeRef, PlantedReason);

			const TArray<FModularTestUnresolvedPluginRef> Companions = { FModularTestUnresolvedPluginRef(ProbeRef) };

			UE::MTF::MountTestCompanions(Companions, [this, ProbeRef, PlantedReason, Probe](TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>> Loaded) mutable
			{
				TEST_ASSERT_EQUAL_INT(TEXT("The companion really did mount"), Loaded.Num(), 1);

				FString SurvivingReason;
				TEST_REQUIRE_TRUE(TEXT("The config-phase failure survives the mount"), UE::MTF::FindCompanionFailureReason(ProbeRef, SurvivingReason));
				TEST_ASSERT_EQUAL_STRING(TEXT("And survives unaltered, not replaced by a mount-phase reason"), SurvivingReason, PlantedReason);
			});
		});
	});

	Describe(TEXT("Shared companion failure attribution"), [this]()
	{
		auto MakeSharedClaimConfigs = []()
		{
			TMap<FString, FModularTestConfig> Configs;
			AddParent(Configs, TEXT("AlphaParent"), MakeEntry(TEXT("SharedTests"), { TEXT("UNarrowSuite") }, TEXT("")));
			AddParent(Configs, TEXT("ZuluParent"), MakeEntry(TEXT("SharedTests"), {}, TEXT("")));

			return Configs;
		};

		const TArray<FString> SharedClaimants = { TEXT("AlphaParent"), TEXT("ZuluParent") };

		auto MakeSharedClaimOwners = [MakeSharedClaimConfigs, SharedClaimants]()
		{
			TMap<FString, FModularTestConfig> Configs = MakeSharedClaimConfigs();
			FModularTestCompanionOwners OwnerByCompanion;

			FModularTestRunner::MergeSharedCompanionClaims(Configs, SharedClaimants, MakeLoadedNames(Configs), OwnerByCompanion);

			return FModularTestRunner::BuildNonOwnerClaimantsByCompanion(OwnerByCompanion);
		};

		// The accepted residual of deleting the run-time fan-out, pinned so re-adding one shows up here as a change.
		// Seeds [A, B] both claim C; A takes every test first in claim order, so B registers no bucket. A test in A's
		// slice fails, so only A enters FailedPlugins, and a dependent declaring a plugin dependency on B now runs.
		It(TEXT("no longer gates a plugin-dependency dependent of a claimant whose slice ended up empty"), [this, MakeSharedClaimOwners]()
		{
			const TMap<FString, TSet<FString>> NonOwnerClaimantsByCompanion = MakeSharedClaimOwners();

			TEST_REQUIRE_TRUE(TEXT("AlphaParent really does claim SharedTests alongside ZuluParent"), IsNonOwnerClaimant(NonOwnerClaimantsByCompanion, TEXT("SharedTests"), TEXT("AlphaParent")));

			TSet<FString> FailedPlugins;
			FModularTestExecutor::RecordFailedPlugin(TEXT("ZuluParent"), FailedPlugins);

			TMap<FString, TSet<FString>> PluginDependencies;
			PluginDependencies.FindOrAdd(TEXT("DependentParent")).Add(TEXT("AlphaParent"));

			FString FailedDep;
			const bool bSkip = FModularTestExecutor::ShouldSkipForFailedPluginDependency(PluginDependencies.Find(TEXT("DependentParent")), FailedPlugins, FailedDep);

			TEST_ASSERT_TRUE(TEXT("The plugin whose slice failed is recorded"), FailedPlugins.Contains(TEXT("ZuluParent")));
			TEST_ASSERT_FALSE(TEXT("The dependent of the empty-slice claimant runs instead of skipping"), bSkip);
		});

		// The signal a sibling slice's failure really does carry: the companion gate, which is live whatever -TestDependencies says.
		It(TEXT("gates a dependent of the companion whichever claimant's slice failed"), [this, MakeSharedClaimOwners]()
		{
			const TMap<FString, TSet<FString>> NonOwnerClaimantsByCompanion = MakeSharedClaimOwners();

			TEST_REQUIRE_TRUE(TEXT("AlphaParent really does claim SharedTests alongside ZuluParent"), IsNonOwnerClaimant(NonOwnerClaimantsByCompanion, TEXT("SharedTests"), TEXT("AlphaParent")));

			TMap<FString, TSet<FString>> CompanionDependencies;
			CompanionDependencies.FindOrAdd(TEXT("DependentTests")).Add(TEXT("SharedTests"));

			TSet<FString> FailedCompanions;
			TSet<FString> FailedPlugins;
			FModularTestExecutor::RecordPrereqSuiteFailure(TEXT("SharedTests"), TEXT("AlphaParent"), false, FailedCompanions, FailedPlugins);

			TSet<FString> NoSkips;
			FString Prereq;
			bool bPrereqFailed = false;
			const bool bSkip = FModularTestExecutor::ShouldSkipForUnsatisfiedPrereq(TEXT("DependentTests"), CompanionDependencies, FailedCompanions, NoSkips, Prereq, bPrereqFailed);

			TEST_ASSERT_TRUE(TEXT("The dependent is gated by the companion, not by the claiming plugin"), bSkip);
			TEST_ASSERT_EQUAL_STRING(TEXT("Gated on the shared companion"), Prereq, TEXT("SharedTests"));
			TEST_ASSERT_FALSE(TEXT("The other claimant is still not marked failed"), FailedPlugins.Contains(TEXT("ZuluParent")));
		});

		It(TEXT("leaves a dependent of an untouched companion running when one companion's slice fails"), [this]()
		{
			TMap<FString, TSet<FString>> CompanionDependencies;
			CompanionDependencies.FindOrAdd(TEXT("DependentTests")).Add(TEXT("OtherTests"));

			TSet<FString> FailedCompanions;
			TSet<FString> FailedPlugins;
			FModularTestExecutor::RecordPrereqSuiteFailure(TEXT("SharedTests"), TEXT("AlphaParent"), true, FailedCompanions, FailedPlugins);

			TEST_REQUIRE_TRUE(TEXT("The failing companion really was recorded"), FailedCompanions.Contains(TEXT("SharedTests")));

			TSet<FString> NoSkips;
			FString Prereq;
			bool bPrereqFailed = false;
			const bool bSkip = FModularTestExecutor::ShouldSkipForUnsatisfiedPrereq(TEXT("DependentTests"), CompanionDependencies, FailedCompanions, NoSkips, Prereq, bPrereqFailed);

			TEST_ASSERT_FALSE(TEXT("A dependent of a different companion runs"), bSkip);
			TEST_ASSERT_TRUE(TEXT("No prerequisite is named"), Prereq.IsEmpty());
		});

		It(TEXT("records nothing for an empty plugin name"), [this]()
		{
			TSet<FString> FailedPlugins;
			FModularTestExecutor::RecordFailedPlugin(FString(), FailedPlugins);

			TEST_ASSERT_EQUAL_INT(TEXT("An unattributable failure records nobody"), FailedPlugins.Num(), 0);
		});

		It(TEXT("records neither the owner nor its claimant when -TestDependencies is off"), [this, MakeSharedClaimOwners]()
		{
			const TMap<FString, TSet<FString>> NonOwnerClaimantsByCompanion = MakeSharedClaimOwners();

			TEST_REQUIRE_TRUE(TEXT("AlphaParent is a non-owner claimant of SharedTests"), IsNonOwnerClaimant(NonOwnerClaimantsByCompanion, TEXT("SharedTests"), TEXT("AlphaParent")));

			TSet<FString> FailedCompanions;
			TSet<FString> FailedPlugins;
			FModularTestExecutor::RecordPrereqSuiteFailure(TEXT("SharedTests"), TEXT("ZuluParent"), false, FailedCompanions, FailedPlugins);

			TEST_ASSERT_TRUE(TEXT("The companion gate stays live"), FailedCompanions.Contains(TEXT("SharedTests")));
			TEST_ASSERT_EQUAL_INT(TEXT("No plugin is recorded"), FailedPlugins.Num(), 0);
		});

		// The blamed set is assigned wholesale here, so without its own fan-out a discovery failure gates none of the claimants.
		It(TEXT("fans a discovery failure out to the failed companion's claimants"), [this, MakeSharedClaimOwners]()
		{
			const TMap<FString, TSet<FString>> NonOwnerClaimantsByCompanion = MakeSharedClaimOwners();

			TEST_REQUIRE_TRUE(TEXT("AlphaParent is a non-owner claimant of SharedTests"), IsNonOwnerClaimant(NonOwnerClaimantsByCompanion, TEXT("SharedTests"), TEXT("AlphaParent")));

			FModularTestExecutor Executor;
			Executor.SetTestDependenciesEnabled(true);
			Executor.SetDiscoveryFailures({ TEXT("SharedTests") }, { TEXT("ZuluParent") }, NonOwnerClaimantsByCompanion);

			TEST_ASSERT_TRUE(TEXT("The blamed owner is recorded"), Executor.GetFailedPlugins().Contains(TEXT("ZuluParent")));
			TEST_ASSERT_TRUE(TEXT("The folded claimant is recorded from a discovery failure"), Executor.GetFailedPlugins().Contains(TEXT("AlphaParent")));
		});

		It(TEXT("leaves a discovery failure unfanned when test dependencies are off"), [this, MakeSharedClaimOwners]()
		{
			const TMap<FString, TSet<FString>> NonOwnerClaimantsByCompanion = MakeSharedClaimOwners();

			TEST_REQUIRE_TRUE(TEXT("AlphaParent is a non-owner claimant of SharedTests"), IsNonOwnerClaimant(NonOwnerClaimantsByCompanion, TEXT("SharedTests"), TEXT("AlphaParent")));

			FModularTestExecutor Executor;
			Executor.SetDiscoveryFailures({ TEXT("SharedTests") }, { TEXT("ZuluParent") }, NonOwnerClaimantsByCompanion);

			TEST_ASSERT_TRUE(TEXT("The blamed owner is still recorded"), Executor.GetFailedPlugins().Contains(TEXT("ZuluParent")));
			TEST_ASSERT_FALSE(TEXT("The claimant is untouched with the flag off"), Executor.GetFailedPlugins().Contains(TEXT("AlphaParent")));
		});

		// The downward contract -TestDependencies promises: a dependent of the plugin whose slice failed is still gated by it.
		It(TEXT("gates a dependent of the plugin whose own slice failed"), [this]()
		{
			TSet<FString> FailedPlugins;
			FModularTestExecutor::RecordFailedPlugin(TEXT("ZuluParent"), FailedPlugins);

			TMap<FString, TSet<FString>> PluginDependencies;
			PluginDependencies.FindOrAdd(TEXT("DependentParent")).Add(TEXT("ZuluParent"));

			FString FailedDep;
			const bool bSkip = FModularTestExecutor::ShouldSkipForFailedPluginDependency(PluginDependencies.Find(TEXT("DependentParent")), FailedPlugins, FailedDep);

			TEST_ASSERT_TRUE(TEXT("The dependent is gated"), bSkip);
			TEST_ASSERT_EQUAL_STRING(TEXT("Gated on the plugin it depends on"), FailedDep, TEXT("ZuluParent"));
		});

		It(TEXT("never gates a plugin with no dependency entry"), [this]()
		{
			const TSet<FString> FailedPlugins = { TEXT("ZuluParent") };

			FString FailedDep;
			const bool bSkip = FModularTestExecutor::ShouldSkipForFailedPluginDependency(nullptr, FailedPlugins, FailedDep);

			TEST_ASSERT_FALSE(TEXT("A plugin with no dependencies runs"), bSkip);
			TEST_ASSERT_TRUE(TEXT("No dependency is named"), FailedDep.IsEmpty());
		});

		It(TEXT("gates on the one declared dependency that failed"), [this]()
		{
			const TSet<FString> Deps = { TEXT("AlphaParent"), TEXT("BravoParent") };
			const TSet<FString> FailedPlugins = { TEXT("BravoParent"), TEXT("UnrelatedParent") };

			FString FailedDep;
			const bool bSkip = FModularTestExecutor::ShouldSkipForFailedPluginDependency(&Deps, FailedPlugins, FailedDep);

			TEST_ASSERT_TRUE(TEXT("The dependent is gated"), bSkip);
			TEST_ASSERT_EQUAL_STRING(TEXT("Names the dependency that failed"), FailedDep, TEXT("BravoParent"));
		});
	});
#endif // WITH_MODULAR_TEST_RUNNER
}
