// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestUnmountSelfTests.h"

#include "Interfaces/IPluginManager.h"
#include "Misc/PackageName.h"
#include "ModularTestConfig.h"
#include "ModularTestRegistry.h"
#include "ModularTestRunner.h"
#include "Modules/ModuleManager.h"
#include "MTFPluginMount.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/Package.h"

void USelfTest_UnmountPlanContract_Spec::Define()
{
#if WITH_MODULAR_TEST_RUNNER
	Describe(TEXT("Registered parent records"), [this]()
	{
		It(TEXT("pairs a name ref with its parent by direct match"), [this]()
		{
			const TArray<FString> Parents = { TEXT("ParentA") };
			const TArray<FModularTestUnresolvedPluginRef> CallerRefs = { FModularTestUnresolvedPluginRef(TEXT("ParentA")) };

			const TArray<FModularTestRegisteredParentRecord> Records = FModularTestRunner::BuildRegisteredParentRecords(Parents, CallerRefs, [](const FString&) { return FString(); });

			TEST_REQUIRE_EQUAL_INT(TEXT("One record"), Records.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("Ref preserved"), Records[0].Ref == CallerRefs[0]);
			TEST_ASSERT_EQUAL_STRING(TEXT("Name recorded"), Records[0].ParentName, TEXT("ParentA"));
		});

		It(TEXT("pairs a Verse-path ref with its parent through the descriptor lookup"), [this]()
		{
			const TArray<FString> Parents = { TEXT("ParentA") };
			const TArray<FModularTestUnresolvedPluginRef> CallerRefs = { FModularTestUnresolvedPluginRef(TEXT("/Some.Domain/ParentAPath")) };

			const TArray<FModularTestRegisteredParentRecord> Records = FModularTestRunner::BuildRegisteredParentRecords(Parents, CallerRefs,
				[](const FString& ParentName) { return ParentName == TEXT("ParentA") ? FString(TEXT("/Some.Domain/ParentAPath")) : FString(); });

			TEST_REQUIRE_EQUAL_INT(TEXT("One record"), Records.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("Original Verse-path ref preserved, not the name"), Records[0].Ref == CallerRefs[0]);
		});

		It(TEXT("synthesizes a name ref for parents with no matching caller ref"), [this]()
		{
			const TArray<FString> Parents = { TEXT("RunAllParent") };
			const TArray<FModularTestUnresolvedPluginRef> NoCallerRefs;

			const TArray<FModularTestRegisteredParentRecord> Records = FModularTestRunner::BuildRegisteredParentRecords(Parents, NoCallerRefs, [](const FString&) { return FString(); });

			TEST_REQUIRE_EQUAL_INT(TEXT("One record"), Records.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("Name-synthesized ref"), Records[0].Ref == FModularTestUnresolvedPluginRef(TEXT("RunAllParent")));
		});
	});

	Describe(TEXT("Unmount plan"), [this]()
	{
		// Shared fabric: parents P1, P2; P1 -> companions C1, CShared; P2 -> companions C2, CShared.
		auto MakeConfigs = []()
		{
			TMap<FString, FModularTestConfig> Configs;

			FModularTestConfig ConfigP1;
			FModularTestConfigEntry EntryC1;
			EntryC1.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("C1"));
			FModularTestConfigEntry EntryShared1;
			EntryShared1.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CShared"));
			ConfigP1.Entries = { EntryC1, EntryShared1 };
			Configs.Add(TEXT("P1"), ConfigP1);

			FModularTestConfig ConfigP2;
			FModularTestConfigEntry EntryC2;
			EntryC2.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("C2"));
			FModularTestConfigEntry EntryShared2;
			EntryShared2.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CShared"));
			ConfigP2.Entries = { EntryC2, EntryShared2 };
			Configs.Add(TEXT("P2"), ConfigP2);

			return Configs;
		};

		auto MakeRecords = []()
		{
			TArray<FModularTestRegisteredParentRecord> Records;
			Records.Add({ FModularTestUnresolvedPluginRef(TEXT("P1")), TEXT("P1") });
			Records.Add({ FModularTestUnresolvedPluginRef(TEXT("P2")), TEXT("P2") });
			return Records;
		};

		auto CleanFacts = [](const FModularTestUnresolvedPluginRef&)
		{
			FModularTestUnmountPluginFacts Facts;
			Facts.bKnown = true;
			Facts.bExplicitlyLoaded = true;
			return Facts;
		};

		const TArray<FModularTestUnresolvedPluginRef> AllCompanions = { FModularTestUnresolvedPluginRef(TEXT("C1")), FModularTestUnresolvedPluginRef(TEXT("C2")), FModularTestUnresolvedPluginRef(TEXT("CShared")) };

		It(TEXT("drops only the exclusive companion and keeps the shared one when one of two parents unmounts"), [this, MakeConfigs, MakeRecords, CleanFacts, AllCompanions]()
		{
			const TArray<FModularTestUnresolvedPluginRef> Targets = { FModularTestUnresolvedPluginRef(TEXT("P1")) };

			const FModularTestUnmountPlan Plan = FModularTestRunner::ComputeUnmountPlan(Targets, MakeRecords(), MakeConfigs(), AllCompanions, CleanFacts);

			TEST_ASSERT_EQUAL_INT(TEXT("One droppable"), Plan.DroppableCompanions.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("C1 dropped"), Plan.DroppableCompanions.Contains(FModularTestUnresolvedPluginRef(TEXT("C1"))));
			TEST_ASSERT_EQUAL_INT(TEXT("P2 remains"), Plan.RemainingUnion.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("Remaining is P2"), Plan.RemainingUnion.Contains(FModularTestUnresolvedPluginRef(TEXT("P2"))));
			TEST_REQUIRE_EQUAL_INT(TEXT("One parent result"), Plan.ParentResults.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("P1 accepted"), Plan.ParentResults[0].Outcome == EModularTestUnmountOutcome::Unmounted);
		});

		It(TEXT("refuses a parent whose droppable companion contains Verse"), [this, MakeConfigs, MakeRecords, AllCompanions]()
		{
			const TArray<FModularTestUnresolvedPluginRef> Targets = { FModularTestUnresolvedPluginRef(TEXT("P1")) };

			const FModularTestUnmountPlan Plan = FModularTestRunner::ComputeUnmountPlan(Targets, MakeRecords(), MakeConfigs(), AllCompanions,
				[](const FModularTestUnresolvedPluginRef& CompanionRef)
				{
					FModularTestUnmountPluginFacts Facts;
					Facts.bKnown = true;
					Facts.bExplicitlyLoaded = true;
					Facts.bCanContainVerse = CompanionRef == FModularTestUnresolvedPluginRef(TEXT("C1"));
					return Facts;
				});

			TEST_REQUIRE_EQUAL_INT(TEXT("One parent result"), Plan.ParentResults.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("P1 refused"), Plan.ParentResults[0].Outcome == EModularTestUnmountOutcome::Refused);
			TEST_ASSERT_TRUE(TEXT("Nothing droppable"), Plan.DroppableCompanions.IsEmpty());
			TEST_ASSERT_EQUAL_INT(TEXT("Both parents remain"), Plan.RemainingUnion.Num(), 2);
		});

		It(TEXT("refuses a parent whose droppable companion has a non-reloadable module"), [this, MakeConfigs, MakeRecords, AllCompanions]()
		{
			const TArray<FModularTestUnresolvedPluginRef> Targets = { FModularTestUnresolvedPluginRef(TEXT("P1")) };

			const FModularTestUnmountPlan Plan = FModularTestRunner::ComputeUnmountPlan(Targets, MakeRecords(), MakeConfigs(), AllCompanions,
				[](const FModularTestUnresolvedPluginRef& CompanionRef)
				{
					FModularTestUnmountPluginFacts Facts;
					Facts.bKnown = true;
					Facts.bExplicitlyLoaded = true;
					if (CompanionRef == FModularTestUnresolvedPluginRef(TEXT("C1")))
					{
						Facts.NonReloadableModule = TEXT("C1Module");
					}
					return Facts;
				});

			TEST_REQUIRE_EQUAL_INT(TEXT("One parent result"), Plan.ParentResults.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("P1 refused"), Plan.ParentResults[0].Outcome == EModularTestUnmountOutcome::Refused);
			TEST_ASSERT_TRUE(TEXT("Reason names the module"), Plan.ParentResults[0].Reason.Contains(TEXT("C1Module")));
		});

		It(TEXT("refuses a parent whose droppable companion is not ExplicitlyLoaded"), [this, MakeConfigs, MakeRecords, AllCompanions]()
		{
			const TArray<FModularTestUnresolvedPluginRef> Targets = { FModularTestUnresolvedPluginRef(TEXT("P1")) };

			const FModularTestUnmountPlan Plan = FModularTestRunner::ComputeUnmountPlan(Targets, MakeRecords(), MakeConfigs(), AllCompanions,
				[](const FModularTestUnresolvedPluginRef& CompanionRef)
				{
					FModularTestUnmountPluginFacts Facts;
					Facts.bKnown = true;
					Facts.bExplicitlyLoaded = CompanionRef != FModularTestUnresolvedPluginRef(TEXT("C1"));
					return Facts;
				});

			TEST_REQUIRE_EQUAL_INT(TEXT("One parent result"), Plan.ParentResults.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("P1 refused"), Plan.ParentResults[0].Outcome == EModularTestUnmountOutcome::Refused);
		});

		It(TEXT("refuses every target sharing a violating companion and shields it for accepted ones"), [this, MakeConfigs, MakeRecords, AllCompanions]()
		{
			// CShared is Verse-bearing; unmounting BOTH parents would drop it, so both refuse.
			const TArray<FModularTestUnresolvedPluginRef> Targets = { FModularTestUnresolvedPluginRef(TEXT("P1")), FModularTestUnresolvedPluginRef(TEXT("P2")) };

			const FModularTestUnmountPlan Plan = FModularTestRunner::ComputeUnmountPlan(Targets, MakeRecords(), MakeConfigs(), AllCompanions,
				[](const FModularTestUnresolvedPluginRef& CompanionRef)
				{
					FModularTestUnmountPluginFacts Facts;
					Facts.bKnown = true;
					Facts.bExplicitlyLoaded = true;
					Facts.bCanContainVerse = CompanionRef == FModularTestUnresolvedPluginRef(TEXT("CShared"));
					return Facts;
				});

			TEST_REQUIRE_EQUAL_INT(TEXT("Two parent results"), Plan.ParentResults.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("P1 refused"), Plan.ParentResults[0].Outcome == EModularTestUnmountOutcome::Refused);
			TEST_ASSERT_TRUE(TEXT("P2 refused"), Plan.ParentResults[1].Outcome == EModularTestUnmountOutcome::Refused);
			TEST_ASSERT_TRUE(TEXT("Nothing droppable"), Plan.DroppableCompanions.IsEmpty());
		});

		It(TEXT("partially refuses: a refused target becomes a keeper and shields its shared companion from an accepted one"), [this, MakeConfigs, MakeRecords, AllCompanions]()
		{
			// C1 is Verse-bearing, so P1 refuses; P2 proceeds and CShared survives because refused P1 still lists it.
			const TArray<FModularTestUnresolvedPluginRef> Targets = { FModularTestUnresolvedPluginRef(TEXT("P1")), FModularTestUnresolvedPluginRef(TEXT("P2")) };

			const FModularTestUnmountPlan Plan = FModularTestRunner::ComputeUnmountPlan(Targets, MakeRecords(), MakeConfigs(), AllCompanions,
				[](const FModularTestUnresolvedPluginRef& CompanionRef)
				{
					FModularTestUnmountPluginFacts Facts;
					Facts.bKnown = true;
					Facts.bExplicitlyLoaded = true;
					Facts.bCanContainVerse = CompanionRef == FModularTestUnresolvedPluginRef(TEXT("C1"));
					return Facts;
				});

			TEST_REQUIRE_EQUAL_INT(TEXT("Two parent results"), Plan.ParentResults.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("P1 refused"), Plan.ParentResults[0].Outcome == EModularTestUnmountOutcome::Refused);
			TEST_ASSERT_TRUE(TEXT("P2 accepted"), Plan.ParentResults[1].Outcome == EModularTestUnmountOutcome::Unmounted);

			TEST_ASSERT_EQUAL_INT(TEXT("Only C2 droppable"), Plan.DroppableCompanions.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("C2 dropped"), Plan.DroppableCompanions.Contains(FModularTestUnresolvedPluginRef(TEXT("C2"))));
			TEST_ASSERT_FALSE(TEXT("CShared shielded by refused P1"), Plan.DroppableCompanions.Contains(FModularTestUnresolvedPluginRef(TEXT("CShared"))));

			TEST_REQUIRE_EQUAL_INT(TEXT("Refused P1 remains registered"), Plan.RemainingUnion.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("Remaining is P1"), Plan.RemainingUnion.Contains(FModularTestUnresolvedPluginRef(TEXT("P1"))));

			TEST_REQUIRE_EQUAL_INT(TEXT("One attribution entry"), Plan.ParentResultIndicesByCompanion.Num(), 1);
			const TArray<int32>* OwnerIndices = Plan.ParentResultIndicesByCompanion.Find(FModularTestUnresolvedPluginRef(TEXT("C2")));
			TEST_REQUIRE_TRUE(TEXT("C2 attribution present"), OwnerIndices != nullptr);
			TEST_REQUIRE_EQUAL_INT(TEXT("One owner"), OwnerIndices->Num(), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("Attributed to P2's result"), (*OwnerIndices)[0], 1);
		});

		It(TEXT("empties the remaining union when the last parent unmounts"), [this, MakeConfigs, CleanFacts, AllCompanions]()
		{
			TArray<FModularTestRegisteredParentRecord> OneRecord;
			OneRecord.Add({ FModularTestUnresolvedPluginRef(TEXT("P1")), TEXT("P1") });

			const TArray<FModularTestUnresolvedPluginRef> Targets = { FModularTestUnresolvedPluginRef(TEXT("P1")) };
			const TArray<FModularTestUnresolvedPluginRef> ActiveCompanions = { FModularTestUnresolvedPluginRef(TEXT("C1")), FModularTestUnresolvedPluginRef(TEXT("CShared")) };

			const FModularTestUnmountPlan Plan = FModularTestRunner::ComputeUnmountPlan(Targets, OneRecord, MakeConfigs(), ActiveCompanions, CleanFacts);

			TEST_ASSERT_TRUE(TEXT("Remaining union empty"), Plan.RemainingUnion.IsEmpty());
			TEST_ASSERT_EQUAL_INT(TEXT("Both companions droppable"), Plan.DroppableCompanions.Num(), 2);
		});

		It(TEXT("reports an unmatched target as NotRegistered without touching the rest"), [this, MakeConfigs, MakeRecords, CleanFacts, AllCompanions]()
		{
			const TArray<FModularTestUnresolvedPluginRef> Targets = { FModularTestUnresolvedPluginRef(TEXT("NoSuchParent")) };

			const FModularTestUnmountPlan Plan = FModularTestRunner::ComputeUnmountPlan(Targets, MakeRecords(), MakeConfigs(), AllCompanions, CleanFacts);

			TEST_REQUIRE_EQUAL_INT(TEXT("One parent result"), Plan.ParentResults.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("NotRegistered"), Plan.ParentResults[0].Outcome == EModularTestUnmountOutcome::NotRegistered);
			TEST_ASSERT_TRUE(TEXT("Nothing droppable"), Plan.DroppableCompanions.IsEmpty());
			TEST_ASSERT_EQUAL_INT(TEXT("Union untouched"), Plan.RemainingUnion.Num(), 2);
		});

		It(TEXT("matches a console-typed name against a Verse-path-mounted parent record"), [this, MakeConfigs, CleanFacts, AllCompanions]()
		{
			TArray<FModularTestRegisteredParentRecord> Records;
			Records.Add({ FModularTestUnresolvedPluginRef(TEXT("/Some.Domain/P1Path")), TEXT("P1") });
			Records.Add({ FModularTestUnresolvedPluginRef(TEXT("P2")), TEXT("P2") });

			const TArray<FModularTestUnresolvedPluginRef> Targets = { FModularTestUnresolvedPluginRef(TEXT("P1")) };

			const FModularTestUnmountPlan Plan = FModularTestRunner::ComputeUnmountPlan(Targets, Records, MakeConfigs(), AllCompanions, CleanFacts);

			TEST_REQUIRE_EQUAL_INT(TEXT("One parent result"), Plan.ParentResults.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("Accepted by name fallback"), Plan.ParentResults[0].Outcome == EModularTestUnmountOutcome::Unmounted);
			TEST_ASSERT_EQUAL_INT(TEXT("Only P2 remains"), Plan.RemainingUnion.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("P2 remains"), Plan.RemainingUnion.Contains(FModularTestUnresolvedPluginRef(TEXT("P2"))));
		});

		It(TEXT("dedups a target listed twice: unmounts it once and reports the duplicate"), [this, MakeConfigs, MakeRecords, CleanFacts, AllCompanions]()
		{
			const TArray<FModularTestUnresolvedPluginRef> Targets = { FModularTestUnresolvedPluginRef(TEXT("P1")), FModularTestUnresolvedPluginRef(TEXT("P1")) };

			const FModularTestUnmountPlan Plan = FModularTestRunner::ComputeUnmountPlan(Targets, MakeRecords(), MakeConfigs(), AllCompanions, CleanFacts);

			TEST_REQUIRE_EQUAL_INT(TEXT("Two parent results"), Plan.ParentResults.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("First P1 unmounts"), Plan.ParentResults[0].Outcome == EModularTestUnmountOutcome::Unmounted);
			TEST_ASSERT_TRUE(TEXT("Second P1 is a duplicate"), Plan.ParentResults[1].Outcome == EModularTestUnmountOutcome::NotRegistered);
			TEST_ASSERT_TRUE(TEXT("Duplicate reason names the collision"), Plan.ParentResults[1].Reason.Contains(TEXT("Duplicate")));

			TEST_ASSERT_EQUAL_INT(TEXT("C1 dropped once, not double-processed"), Plan.DroppableCompanions.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("C1 dropped"), Plan.DroppableCompanions.Contains(FModularTestUnresolvedPluginRef(TEXT("C1"))));

			TEST_REQUIRE_EQUAL_INT(TEXT("Only P2 remains"), Plan.RemainingUnion.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("Remaining is P2"), Plan.RemainingUnion.Contains(FModularTestUnresolvedPluginRef(TEXT("P2"))));
		});
	});

	Describe(TEXT("Registry companion removal"), [this]()
	{
		// The registry is a process-wide singleton, so these seed unmistakably fake names and unwind them before returning.
		const FString ParentOne = TEXT("MTF_SelfTest_RemovalParentOne");
		const FString ParentTwo = TEXT("MTF_SelfTest_RemovalParentTwo");
		const FString CompanionZero = TEXT("MTF_SelfTest_RemovalCompanionZero");
		const FString CompanionOne = TEXT("MTF_SelfTest_RemovalCompanionOne");
		const FString CompanionTwo = TEXT("MTF_SelfTest_RemovalCompanionTwo");
		const FString CompanionThree = TEXT("MTF_SelfTest_RemovalCompanionThree");

		It(TEXT("removes only the named companion's registrations"), [this, ParentOne, ParentTwo, CompanionOne, CompanionTwo]()
		{
			// Two classes under the same (parent, companion) pair: removal must take both, not just the first match.
			FModularTestRegistry& Registry = FModularTestRegistry::Get();
			Registry.AddDiscoveredTest(ParentOne, CompanionOne, UModularTest::StaticClass());
			Registry.AddDiscoveredTest(ParentOne, CompanionOne, UModularSpec::StaticClass());
			Registry.AddDiscoveredTest(ParentOne, CompanionTwo, UModularTest::StaticClass());
			Registry.AddDiscoveredTest(ParentTwo, CompanionOne, UModularTest::StaticClass());

			Registry.RemoveCompanion(CompanionOne);

			const FModularTestRegistration* ParentOneRegistration = Registry.FindRegistration(ParentOne);
			const bool bParentOneSurvives = ParentOneRegistration != nullptr;
			const int32 ParentOneEntryCount = bParentOneSurvives ? ParentOneRegistration->TestClasses.Num() : 0;
			const FString SurvivingCompanion = ParentOneEntryCount > 0 ? ParentOneRegistration->TestClasses[0].TestCompanion : FString();
			const bool bParentTwoPruned = Registry.FindRegistration(ParentTwo) == nullptr;

			int32 RemovedCompanionEntriesLeft = 0;
			if (bParentOneSurvives)
			{
				for (const FRegisteredTestClass& Entry : ParentOneRegistration->TestClasses)
				{
					if (Entry.TestCompanion == CompanionOne)
					{
						++RemovedCompanionEntriesLeft;
					}
				}
			}

			Registry.RemoveCompanion(CompanionTwo);

			TEST_REQUIRE_TRUE(TEXT("Parent one survives"), bParentOneSurvives);
			TEST_ASSERT_EQUAL_INT(TEXT("Both classes under the removed companion are gone"), RemovedCompanionEntriesLeft, 0);
			TEST_REQUIRE_EQUAL_INT(TEXT("Parent one keeps exactly one entry"), ParentOneEntryCount, 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("Survivor is the untouched companion"), SurvivingCompanion, CompanionTwo);
			TEST_ASSERT_TRUE(TEXT("Parent two pruned along with its only companion"), bParentTwoPruned);
		});

		It(TEXT("drops the parent entry when its last companion is removed"), [this, ParentOne, CompanionOne]()
		{
			FModularTestRegistry& Registry = FModularTestRegistry::Get();
			Registry.AddDiscoveredTest(ParentOne, CompanionOne, UModularTest::StaticClass());
			TEST_REQUIRE_TRUE(TEXT("Parent registered"), Registry.GetAllRegistrations().Contains(ParentOne));

			Registry.RemoveCompanion(CompanionOne);

			TEST_ASSERT_FALSE(TEXT("Parent key removed, not left empty"), Registry.GetAllRegistrations().Contains(ParentOne));
		});

		It(TEXT("prunes companion-dependency edges on both sides"), [this, CompanionZero, CompanionOne, CompanionTwo, CompanionThree]()
		{
			FModularTestRegistry& Registry = FModularTestRegistry::Get();
			TMap<FString, TSet<FString>>& Dependencies = Registry.GetMutableCompanionDependencies();
			Dependencies.FindOrAdd(CompanionOne).Add(CompanionZero);
			Dependencies.FindOrAdd(CompanionTwo).Add(CompanionOne);
			Dependencies.FindOrAdd(CompanionTwo).Add(CompanionThree);
			Dependencies.FindOrAdd(CompanionThree).Add(CompanionOne);

			Registry.RemoveCompanion(CompanionOne);

			const bool bRemovedKeyPresent = Dependencies.Contains(CompanionOne);
			const bool bEmptiedEdgePresent = Dependencies.Contains(CompanionThree);
			const TSet<FString>* CompanionTwoPrereqs = Dependencies.Find(CompanionTwo);
			const bool bCompanionTwoEdgeSurvives = CompanionTwoPrereqs != nullptr;
			const int32 CompanionTwoPrereqCount = bCompanionTwoEdgeSurvives ? CompanionTwoPrereqs->Num() : 0;
			const bool bSurvivorIsUnrelated = bCompanionTwoEdgeSurvives && CompanionTwoPrereqs->Contains(CompanionThree);

			Dependencies.Remove(CompanionTwo);

			TEST_ASSERT_FALSE(TEXT("Removed companion's own key is gone"), bRemovedKeyPresent);
			TEST_ASSERT_FALSE(TEXT("Edge emptied by the removal is gone too"), bEmptiedEdgePresent);
			TEST_REQUIRE_TRUE(TEXT("Still-populated edge survives"), bCompanionTwoEdgeSurvives);
			TEST_REQUIRE_EQUAL_INT(TEXT("One prerequisite left"), CompanionTwoPrereqCount, 1);
			TEST_ASSERT_TRUE(TEXT("Survivor is the unrelated prerequisite"), bSurvivorIsUnrelated);
		});

		It(TEXT("leaves plugin dependencies untouched"), [this, ParentOne, CompanionOne]()
		{
			FModularTestRegistry& Registry = FModularTestRegistry::Get();
			TMap<FString, TSet<FString>>& PluginDependencies = Registry.GetMutablePluginDependencies();
			PluginDependencies.FindOrAdd(ParentOne).Add(CompanionOne);

			Registry.RemoveCompanion(CompanionOne);

			const TSet<FString>* ParentOnePrereqs = PluginDependencies.Find(ParentOne);
			const bool bParentOneEdgeSurvives = ParentOnePrereqs != nullptr;
			const bool bValueSetIntact = bParentOneEdgeSurvives && ParentOnePrereqs->Contains(CompanionOne);

			PluginDependencies.Remove(ParentOne);

			TEST_REQUIRE_TRUE(TEXT("Parent-keyed edge survives"), bParentOneEdgeSurvives);
			TEST_ASSERT_TRUE(TEXT("Its value set is left alone"), bValueSetIntact);
		});

		It(TEXT("is a no-op for a companion that was never registered"), [this, ParentOne, CompanionOne]()
		{
			FModularTestRegistry& Registry = FModularTestRegistry::Get();
			Registry.AddDiscoveredTest(ParentOne, CompanionOne, UModularTest::StaticClass());
			const int32 RegistrationCountBefore = Registry.GetAllRegistrations().Num();

			Registry.RemoveCompanion(TEXT("MTF_SelfTest_RemovalCompanionNeverRegistered"));

			TEST_ASSERT_EQUAL_INT(TEXT("Registration count unchanged"), Registry.GetAllRegistrations().Num(), RegistrationCountBefore);
			const FModularTestRegistration* ParentOneRegistration = Registry.FindRegistration(ParentOne);
			TEST_REQUIRE_TRUE(TEXT("Seeded parent still present"), ParentOneRegistration != nullptr);
			TEST_ASSERT_EQUAL_INT(TEXT("Its entry survives"), ParentOneRegistration->TestClasses.Num(), 1);

			Registry.RemoveCompanion(CompanionOne);
			Registry.RemoveCompanion(CompanionOne);
			TEST_ASSERT_TRUE(TEXT("Repeating the removal stays a no-op"), Registry.FindRegistration(ParentOne) == nullptr);
		});

		It(TEXT("leaves Python file fingerprints intact"), [this, CompanionOne]()
		{
			FModularTestRegistry& Registry = FModularTestRegistry::Get();
			const FString ProbeFile = TEXT("MTF_SelfTest_RemovalProbe.py");
			FPythonFileFingerprint Fingerprint;
			Fingerprint.Size = 1234;
			Fingerprint.ContentHash = 5678;
			Registry.RecordPythonFile(ProbeFile, Fingerprint);

			Registry.RemoveCompanion(CompanionOne);

			TEST_ASSERT_FALSE(TEXT("Fingerprint still recorded after the removal"), Registry.HasPythonFileChanged(ProbeFile, Fingerprint));

			Registry.ForgetPythonFile(ProbeFile);
		});
	});
#endif
}

namespace
{
	const FString GUnmountFixtureName = TEXT("ModularTestUnmountFixture");
	const FString GUnmountFixtureMountPoint = TEXT("/ModularTestUnmountFixture/");
}

bool USelfTest_PluginUnmountCycle::ShouldSkip_Implementation(FString& OutReason) const
{
	if (!IPluginManager::Get().FindPlugin(GUnmountFixtureName).IsValid())
	{
		OutReason = TEXT("Fixture plugin ModularTestUnmountFixture is not present in this build");
		return true;
	}

	if (!UE::MTF::AreRequiredModulesAvailable(GUnmountFixtureName))
	{
		OutReason = TEXT("Fixture module is not built into this binary");
		return true;
	}

	return false;
}

void USelfTest_PluginUnmountCycle::RunTest_Implementation(UModularTestSuite* Suite)
{
	FModuleManager& ModuleManager = FModuleManager::Get();

	TEST_REQUIRE_FALSE(TEXT("Fixture module starts unloaded"), ModuleManager.IsModuleLoaded(TEXT("ModularTestUnmountFixture")));
	TEST_REQUIRE_FALSE(TEXT("Fixture mount point starts absent"), FPackageName::MountPointExists(GUnmountFixtureMountPoint));

	bool bMountCompleted = false;
	UE::MTF::MountTestCompanions({ FModularTestUnresolvedPluginRef(GUnmountFixtureName) },
		[&bMountCompleted](TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>)
		{
			bMountCompleted = true;
		},
		{}, TEXT("[UnmountCycleTest]"));
	TEST_REQUIRE_TRUE(TEXT("Fixture mount completed synchronously via the local resolver"), bMountCompleted);

	TSharedPtr<IPlugin> Fixture = IPluginManager::Get().FindPlugin(GUnmountFixtureName);
	TEST_REQUIRE_TRUE(TEXT("Fixture plugin found"), Fixture.IsValid());
	TEST_REQUIRE_TRUE(TEXT("Fixture mounted"), Fixture->IsMounted());
	TEST_REQUIRE_TRUE(TEXT("Fixture module loaded"), ModuleManager.IsModuleLoaded(TEXT("ModularTestUnmountFixture")));
	TEST_REQUIRE_TRUE(TEXT("Fixture mount point registered"), FPackageName::MountPointExists(GUnmountFixtureMountPoint));

	// A transient package under the mount point gives the deferred purge something observable to collect.
	// No RF_Standalone: it would root the object past the purge GC, and the unmount leak sweep flags a stranded object.
	ProbePackagePath = GUnmountFixtureMountPoint + TEXT("UnmountPurgeProbe");
	UPackage* ProbePackage = CreatePackage(*ProbePackagePath);
	NewObject<UObjectRedirector>(ProbePackage, TEXT("PurgeProbeObject"), RF_Public);
	TEST_REQUIRE_TRUE(TEXT("Probe package exists"), FindPackage(nullptr, *ProbePackagePath) != nullptr);

	FText FailReason;
	const bool bUnmounted = IPluginManager::Get().UnmountExplicitlyLoadedPlugin(GUnmountFixtureName, &FailReason, /*bAllowUnloadCode=*/false);
	TEST_REQUIRE_TRUE(TEXT("Unmount succeeded"), bUnmounted);

	TEST_ASSERT_FALSE(TEXT("Fixture module shut down synchronously"), ModuleManager.IsModuleLoaded(TEXT("ModularTestUnmountFixture")));
	TEST_ASSERT_FALSE(TEXT("Fixture mount point unregistered synchronously"), FPackageName::MountPointExists(GUnmountFixtureMountPoint));

	bAwaitingPurge = true;
}

bool USelfTest_PluginUnmountCycle::IsTestComplete_Implementation()
{
	if (bCycleComplete || HasFatalFailure())
	{
		return true;
	}

	if (bAwaitingPurge)
	{
		// The purge GC runs on a later core tick (DeferredPluginsToGC), never in the unmount call stack.
		if (FindPackage(nullptr, *ProbePackagePath) != nullptr)
		{
			return false;
		}

		bAwaitingPurge = false;
		bCycleComplete = RemountAndFinish();
		return bCycleComplete;
	}

	return true;
}

bool USelfTest_PluginUnmountCycle::RemountAndFinish()
{
	FModuleManager& ModuleManager = FModuleManager::Get();

	bool bRemountCompleted = false;
	UE::MTF::MountTestCompanions({ FModularTestUnresolvedPluginRef(GUnmountFixtureName) },
		[&bRemountCompleted](TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>)
		{
			bRemountCompleted = true;
		},
		{}, TEXT("[UnmountCycleTest]"));
	MTF_REQUIRE_TRUE(this, TEXT("Fixture remount completed synchronously via the local resolver"), bRemountCompleted);

	TSharedPtr<IPlugin> Fixture = IPluginManager::Get().FindPlugin(GUnmountFixtureName);
	MTF_REQUIRE_TRUE(this, TEXT("Fixture plugin found after remount"), Fixture.IsValid());
	MTF_REQUIRE_TRUE(this, TEXT("Fixture remounted"), Fixture->IsMounted());
	MTF_REQUIRE_TRUE(this, TEXT("Fixture module reloaded after remount"), ModuleManager.IsModuleLoaded(TEXT("ModularTestUnmountFixture")));
	MTF_REQUIRE_TRUE(this, TEXT("Fixture mount point re-registered"), FPackageName::MountPointExists(GUnmountFixtureMountPoint));

	return true;
}

void USelfTest_PluginUnmountCycle::Teardown_Implementation(UModularTestSuite* Suite)
{
	TSharedPtr<IPlugin> Fixture = IPluginManager::Get().FindPlugin(GUnmountFixtureName);
	if (Fixture.IsValid() && Fixture->IsMounted())
	{
		FText FailReason;
		IPluginManager::Get().UnmountExplicitlyLoadedPlugin(GUnmountFixtureName, &FailReason, /*bAllowUnloadCode=*/false);
	}
}
