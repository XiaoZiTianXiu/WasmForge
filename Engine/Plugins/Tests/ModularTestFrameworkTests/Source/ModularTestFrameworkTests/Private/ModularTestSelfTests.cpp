// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestSelfTests.h"
#include "IModularTestContentPreparer.h"
#include "IModularTestDiscoveryProvider.h"
#include "ModularTestResolverHandles.h"
#include "E2E/MTFAcc_RenderingWorker.h"
#include "E2E/MTFAcc_SuiteHooks.h"
#include "E2E/MTFE2EWarmPool.h"
#include "E2E/MTFInitReadiness.h"
#include "E2E/MTFServerReadiness.h"
#include "HAL/PlatformProcess.h"
#include "ModularTestConfigRegistry.h"
#include "ModularTestDiscovery.h"
#include "ModularTestEnvFingerprint.h"
#include "ModularTestLiveEvents.h"
#include "ModularTestLiveStatus.h"
#include "ModularTestRegistry.h"
#include "ModularTestRunner.h"
#include "ModularTestScheduler.h"
#include "ModularTestExecutor.h"
#include "MTFAutomationShim.h"
#include "MTFTimeoutSettings.h"
#include "MTFTimeoutTypes.h"
#include "ControlFlow.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Engine.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/AutomationTest.h"
#include "AutomationWorkerMessages.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/PackageName.h"
#include "Misc/ScopedCVar.h"
#include "Misc/ScopeExit.h"
#include "Misc/Paths.h"
#include "Engine/World.h"
#include "Features/IModularFeatures.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/EnsureScope.h"
#include "Misc/CoreDelegates.h"
#include "Misc/ConfigCacheIni.h"
#include "ModularTestSuite.h"
#include "ModularTestErrorCapture.h"
#include "MTFPluginMount.h"
#include "MTFProgressNotification.h"
#include "MTFResolverWaterfall.h"
#include "E2E/E2EAcceptanceTests.h"
#include "E2E/ModularTestE2ESuite.h"
#include "E2E/MTFBackendRequirement.h"
#include "E2E/MTFEnv.h"
#include "E2E/MTFWaitHeartbeat.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ModularTestSelfTests)

IMPLEMENT_MODULE(FDefaultModuleImpl, ModularTestFrameworkTests)

void USelfTest_SuiteOwnerContext::RunTest_Implementation(UModularTestSuite* Suite)
{
	const FString FixtureId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString FirstParent = TEXT("SuiteOwnerContext_OwnerA_") + FixtureId;
	const FString SecondParent = TEXT("SuiteOwnerContext_OwnerB_") + FixtureId;
	const FString Companion = TEXT("SuiteOwnerContext_Companion_") + FixtureId;

	TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
	Entry->SetStringField(TEXT("TestPlugin"), Companion);
	TSharedRef<FJsonObject> Descriptor = MakeShared<FJsonObject>();
	Descriptor->SetStringField(TEXT("VersePath"), TEXT("/example.com/OwnerA"));
	Descriptor->SetObjectField(TEXT("TestConfig"), Entry);

	FModularTestConfig Config;
	TEST_REQUIRE_TRUE(TEXT("Owner descriptor parses"), FModularTestConfig::TryParseFromDescriptorJson(Descriptor, TEXT("OwnerA.uplugin"), Config));
	AssertEqual_String(TEXT("Context identifies the owner, not its companion"), Config.OwnerPlugin.ToString(), TEXT("/example.com/OwnerA"));

	TMap<FString, FModularTestConfig> Configs;
	Configs.Add(FirstParent, Config);
	Descriptor->SetStringField(TEXT("VersePath"), TEXT("/example.com/OwnerB"));
	TEST_REQUIRE_TRUE(TEXT("Second owner descriptor parses"), FModularTestConfig::TryParseFromDescriptorJson(Descriptor, TEXT("OwnerB.uplugin"), Config));
	Configs.Add(SecondParent, Config);

	TEST_REQUIRE_TRUE(TEXT("Standalone config parses"), FModularTestConfig::TryParseTestConfigValue(Descriptor->TryGetField(TEXT("TestConfig")), TEXT("Standalone"), Config));
	AssertTrue(TEXT("Reused parser output does not retain another descriptor's owner"), Config.OwnerPlugin.IsEmpty());

	FModularTestRegistry& Registry = FModularTestRegistry::Get();
	ON_SCOPE_EXIT
	{
		Registry.RemoveCompanion(Companion);
	};

	Registry.AddDiscoveredTest(FirstParent, Companion, USelfTest_BasicAssertions::StaticClass());
	Registry.AddDiscoveredTest(SecondParent, Companion, USelfTest_BasicAssertions::StaticClass());
	TArray<FModularTestBucket> Buckets = FModularTestScheduler::BuildBuckets({ FirstParent, SecondParent }, Configs);
	TEST_REQUIRE_EQUAL_INT(TEXT("Shared companion and suite class retain separate owner buckets"), Buckets.Num(), 2);

	FModularTestBucket& First = Buckets[0];
	FModularTestBucket& Second = Buckets[1];
	TEST_REQUIRE_TRUE(TEXT("Both buckets have suite instances"), First.Suite.IsValid() && Second.Suite.IsValid());
	AssertEqual_String(TEXT("First bucket belongs to the first parent"), First.PluginName, FirstParent);
	AssertEqual_String(TEXT("Second bucket belongs to the second parent"), Second.PluginName, SecondParent);
	AssertTrue(TEXT("Owners do not share their suite instance"), First.Suite.Get() != Second.Suite.Get());
	AssertTrue(TEXT("Both owners use the same suite class"), First.Suite->GetClass() == Second.Suite->GetClass());
	AssertEqual_String(TEXT("First suite receives its descriptor owner"), First.Suite->GetTestConfigOwner(), TEXT("/example.com/OwnerA"));
	AssertEqual_String(TEXT("Second suite receives its descriptor owner"), Second.Suite->GetTestConfigOwner(), TEXT("/example.com/OwnerB"));

	TStrongObjectPtr<UModularTestSuite> OriginalSuite(First.Suite.Get());
	FModularTestScheduler::RebuildBucket(First);
	TEST_REQUIRE_TRUE(TEXT("Rebuilding creates a fresh suite"), First.Suite.IsValid() && First.Suite.Get() != OriginalSuite.Get());
	AssertEqual_String(TEXT("Rebuilding preserves the owning reference"), First.Suite->GetTestConfigOwner(), TEXT("/example.com/OwnerA"));
	AssertEqual_String(TEXT("Rebuilding one owner leaves the other untouched"), Second.Suite->GetTestConfigOwner(), TEXT("/example.com/OwnerB"));

	const FString EmptyOwnerParent = TEXT("SuiteOwnerContext_EmptyOwner_") + FixtureId;
	const FString MissingConfigParent = TEXT("SuiteOwnerContext_MissingConfig_") + FixtureId;
	Configs.Add(EmptyOwnerParent, Config);
	Registry.AddDiscoveredTest(EmptyOwnerParent, Companion, USelfTest_BasicAssertions::StaticClass());
	Registry.AddDiscoveredTest(MissingConfigParent, Companion, USelfTest_BasicAssertions::StaticClass());

	TArray<FModularTestBucket> FallbackBuckets = FModularTestScheduler::BuildBuckets({ EmptyOwnerParent, MissingConfigParent }, Configs);
	TEST_REQUIRE_EQUAL_INT(TEXT("Both owner fallback registrations produce buckets"), FallbackBuckets.Num(), 2);
	TEST_REQUIRE_TRUE(TEXT("Both owner fallback buckets have suite instances"), FallbackBuckets[0].Suite.IsValid() && FallbackBuckets[1].Suite.IsValid());
	AssertEqual_String(TEXT("An explicit config with no owner falls back to the parent plugin"), FallbackBuckets[0].Suite->GetTestConfigOwner(), EmptyOwnerParent);
	AssertEqual_String(TEXT("An absent config falls back to the parent plugin"), FallbackBuckets[1].Suite->GetTestConfigOwner(), MissingConfigParent);

	AssertTrue(TEXT("Ownership is not stored on the suite CDO"), GetDefault<UDefaultModularTestSuite>()->GetTestConfigOwner().IsEmpty());
}

void USelfTest_DiscoveryErrorState::RunTest_Implementation(UModularTestSuite* Suite)
{
	const auto HasBrokenClasses = [](const FModularTestRegistration* Registration)
	{
		return Registration && Registration->TestClasses.ContainsByPredicate([](const FRegisteredTestClass& Entry)
		{
			return Entry.TestCompanion == TEXT("BrokenCompanion");
		});
	};

	for (const bool bRegisterValidFirst : { true, false })
	{
		FModularTestRegistry Registry;
		AssertTrue(TEXT("Discovery begins without errors"), Registry.GetDiscoveryErrors().IsEmpty());
		Registry.GetMutablePluginDependencies().FindOrAdd(TEXT("MixedParent")).Add(TEXT("OtherParent"));
		Registry.GetMutablePluginDependencies().FindOrAdd(TEXT("OtherParent")).Add(TEXT("BaseParent"));
		Registry.GetMutableCompanionDependencies().FindOrAdd(TEXT("HealthyCompanion")).Add(TEXT("BrokenCompanion"));
		Registry.GetMutableCompanionDependencies().FindOrAdd(TEXT("BrokenCompanion")).Add(TEXT("BaseCompanion"));

		if (bRegisterValidFirst)
		{
			Registry.AddDiscoveredTest(TEXT("MixedParent"), TEXT("HealthyCompanion"), USelfTest_BasicAssertions::StaticClass());
		}

		Registry.AddDiscoveredTest(TEXT("MixedParent"), TEXT("BrokenCompanion"), USelfTest_BasicAssertions::StaticClass());
		Registry.AddDiscoveredTest(TEXT("OtherParent"), TEXT("BrokenCompanion"), USelfTest_BasicAssertions::StaticClass());
		TEST_REQUIRE_TRUE(TEXT("The failing companion has partial classes under both parents"), HasBrokenClasses(Registry.FindRegistration(TEXT("MixedParent"))) && HasBrokenClasses(Registry.FindRegistration(TEXT("OtherParent"))));
		Registry.RecordDiscoveryError(TEXT("BrokenCompanion"), TEXT("BrokenTest.py"), TEXT("Import failed"));
		if (!bRegisterValidFirst)
		{
			Registry.AddDiscoveredTest(TEXT("MixedParent"), TEXT("HealthyCompanion"), USelfTest_BasicAssertions::StaticClass());
		}

		Registry.AddDiscoveredTest(TEXT("MixedParent"), TEXT("BrokenCompanion"), USelfTest_AssertIsValid::StaticClass());
		Registry.AddDiscoveredTest(TEXT("LateParent"), TEXT("BrokenCompanion"), USelfTest_AssertIsValid::StaticClass());
		const FModularTestRegistration* HealthyRegistration = Registry.FindRegistration(TEXT("MixedParent"));
		TEST_REQUIRE_TRUE(TEXT("The healthy companion remains registered regardless of discovery order"), HealthyRegistration != nullptr);
		TEST_REQUIRE_EQUAL_INT(TEXT("The mixed parent retains only its healthy class"), HealthyRegistration->TestClasses.Num(), 1);
		AssertEqual_String(TEXT("Quarantine preserves the healthy companion"), HealthyRegistration->TestClasses[0].TestCompanion, TEXT("HealthyCompanion"));
		AssertTrue(TEXT("Quarantine preserves the healthy test class"), HealthyRegistration->TestClasses[0].TestClass.Get() == USelfTest_BasicAssertions::StaticClass());
		for (const TPair<FString, FModularTestRegistration>& Registration : Registry.GetAllRegistrations())
		{
			AssertFalse(TEXT("Neither partial nor later classes from the failed companion survive under any parent"), HasBrokenClasses(&Registration.Value));
		}

		AssertEqual_Int(TEXT("Valid tests do not hide the failing companion"), Registry.GetDiscoveryErrors().Num(), 1);
		const TMap<FString, FString>* InitialErrors = Registry.GetDiscoveryErrors().Find(TEXT("BrokenCompanion"));
		TEST_REQUIRE_TRUE(TEXT("Errors are attributed to the resolved companion"), InitialErrors != nullptr);
		const FString* InitialDiagnostic = InitialErrors->Find(TEXT("BrokenTest.py"));
		TEST_REQUIRE_TRUE(TEXT("The failing source remains recorded regardless of discovery order"), InitialDiagnostic != nullptr);
		AssertEqual_String(TEXT("Valid tests preserve the failing source's diagnostic"), *InitialDiagnostic, TEXT("Import failed"));

		Registry.RecordDiscoveryError(TEXT("BrokenCompanion"), TEXT("OtherBrokenTest.py"), TEXT("Other import failed"));
		Registry.RecordDiscoveryError(TEXT("BrokenCompanion"), TEXT("BrokenTest.py"), TEXT("Retry failed"));
		const TMap<FString, FString>* CompanionErrors = Registry.GetDiscoveryErrors().Find(TEXT("BrokenCompanion"));
		TEST_REQUIRE_TRUE(TEXT("The failing companion remains recorded after retry"), CompanionErrors != nullptr);
		AssertEqual_Int(TEXT("Repeated failure is deduplicated without losing another source"), CompanionErrors->Num(), 2);
		const FString* LatestDiagnostic = CompanionErrors->Find(TEXT("BrokenTest.py"));
		const FString* OtherDiagnostic = CompanionErrors->Find(TEXT("OtherBrokenTest.py"));
		TEST_REQUIRE_TRUE(TEXT("Both failing sources remain recorded after retry"), LatestDiagnostic != nullptr && OtherDiagnostic != nullptr);
		AssertEqual_String(TEXT("The latest diagnostic is retained"), *LatestDiagnostic, TEXT("Retry failed"));
		AssertEqual_String(TEXT("Retry preserves another source's diagnostic"), *OtherDiagnostic, TEXT("Other import failed"));

		const TSet<FString>* MixedParentDependencies = Registry.GetPluginDependencies().Find(TEXT("MixedParent"));
		const TSet<FString>* FailedParentDependencies = Registry.GetPluginDependencies().Find(TEXT("OtherParent"));
		const TSet<FString>* HealthyDependencies = Registry.GetCompanionDependencies().Find(TEXT("HealthyCompanion"));
		const TSet<FString>* FailedDependencies = Registry.GetCompanionDependencies().Find(TEXT("BrokenCompanion"));
		TEST_REQUIRE_TRUE(TEXT("Quarantine retains parent and companion dependency records"), MixedParentDependencies && FailedParentDependencies && HealthyDependencies && FailedDependencies);
		AssertTrue(TEXT("The healthy parent still depends on the failed parent"), MixedParentDependencies->Contains(TEXT("OtherParent")));
		AssertTrue(TEXT("The failed parent's prerequisite remains recorded"), FailedParentDependencies->Contains(TEXT("BaseParent")));
		AssertTrue(TEXT("The healthy companion still depends on the failed companion"), HealthyDependencies->Contains(TEXT("BrokenCompanion")));
		AssertTrue(TEXT("The failed companion's prerequisite remains recorded"), FailedDependencies->Contains(TEXT("BaseCompanion")));

		Registry.Clear();
		AssertTrue(TEXT("The next discovery does not inherit stale failures"), Registry.GetDiscoveryErrors().IsEmpty());
		Registry.AddDiscoveredTest(TEXT("MixedParent"), TEXT("BrokenCompanion"), USelfTest_BasicAssertions::StaticClass());
		AssertTrue(TEXT("Clearing discovery releases the companion quarantine"), HasBrokenClasses(Registry.FindRegistration(TEXT("MixedParent"))));
	}
}

namespace UE::MTF::SelfTests
{
	class FMTFSelfTestFallbackResolver : public IModularTestResolver
	{
	public:
		int32 GetPriority() const override
		{
			return 0;
		}

		TFunction<void(TConstArrayView<FModularTestUnresolvedPluginRef>, TFunction<void(TArray<FModularTestResolvedPluginResult>)>, TFunction<bool()>)> OnResolvePlugins;
		TFunction<void(TConstArrayView<FModularTestUnresolvedPluginRef>, TFunction<void(TArray<FModularTestResolvedConfigResult>)>, TFunction<bool()>)> OnResolvePluginTestConfigs;

		void ResolvePlugins(TConstArrayView<FModularTestUnresolvedPluginRef> PluginsToResolve, TFunction<void(TArray<FModularTestResolvedPluginResult>)> OnComplete, TFunction<bool()> IsCancelled, const TOptional<EModularTestResolutionPreference>& ResolutionPreference) override
		{
			OnResolvePlugins(PluginsToResolve, MoveTemp(OnComplete), MoveTemp(IsCancelled));
		}

		void ResolvePluginTestConfigs(TConstArrayView<FModularTestUnresolvedPluginRef> PluginsToResolve, TFunction<void(TArray<FModularTestResolvedConfigResult>)> OnComplete, TFunction<bool()> IsCancelled, const TOptional<EModularTestResolutionPreference>& ResolutionPreference) override
		{
			OnResolvePluginTestConfigs(PluginsToResolve, MoveTemp(OnComplete), MoveTemp(IsCancelled));
		}
	};

	class FMTFSelfTestFallbackHandle : public IModularTestResolvedPluginHandle, public IModularTestResolvedConfigHandle
	{
	public:
		const FString& GetResolvedName() const override
		{
			return Name;
		}

		const FString& GetParentName() const override
		{
			return Name;
		}

		const FModularTestConfig& GetTestConfig() const override
		{
			return Config;
		}

		TSharedPtr<IModularTestResolver> GetResolver() const override
		{
			return nullptr;
		}

	private:
		FString Name = TEXT("ResolvedFallbackProbe");
		FModularTestConfig Config;
	};

	struct FMTFSelfTestFallbackCase
	{
		const TCHAR* Name;
		bool bAllowFallback;
		bool bLowerSucceeds;
	};

	template <typename HandleType>
	void CheckMTFResolverFallback(UModularTest* Test, const TCHAR* HandleLabel, TSharedRef<HandleType> SuccessHandle)
	{
		const FMTFSelfTestFallbackCase Cases[] =
		{
			{ TEXT("deferred error then success"), true, true },
			{ TEXT("deferred error then unhandled"), true, false },
			{ TEXT("terminal error"), false, true },
		};

		for (const FMTFSelfTestFallbackCase& TestCase : Cases)
		{
			const FString Context = FString(HandleLabel) + TEXT(": ") + TestCase.Name;
			const FModularTestUnresolvedPluginRef Input(TEXT("/example.com/FallbackProbe"));
			const FString OriginalDiagnostic = TEXT("Preferred provider could not authenticate");
			const TSharedRef<FMTFSelfTestFallbackResolver> FirstResolver = MakeShared<FMTFSelfTestFallbackResolver>();
			const TSharedRef<FMTFSelfTestFallbackResolver> LowerResolver = MakeShared<FMTFSelfTestFallbackResolver>();
			int32 FirstCalls = 0;
			int32 LowerCalls = 0;
			int32 CompletionCalls = 0;
			bool bFirstReceivedInput = false;
			bool bLowerReceivedInput = false;
			TArray<TModularTestResolutionResult<HandleType>> CompletedResults;

			auto FirstHandler = [TestCase, Input, OriginalDiagnostic, &FirstCalls, &bFirstReceivedInput](TConstArrayView<FModularTestUnresolvedPluginRef> Inputs, TFunction<void(TArray<TModularTestResolutionResult<HandleType>>)> OnComplete, TFunction<bool()>)
			{
				++FirstCalls;
				bFirstReceivedInput = Inputs.Num() == 1 && Inputs[0] == Input;
				TModularTestResolutionResult<HandleType> Failure{ Input, MakeError(FText::FromString(OriginalDiagnostic)) };
				Failure.bAllowFallback = TestCase.bAllowFallback;
				TArray<TModularTestResolutionResult<HandleType>> Results;
				Results.Add(MoveTemp(Failure));
				OnComplete(MoveTemp(Results));
			};
			auto LowerHandler = [TestCase, Input, SuccessHandle, &LowerCalls, &bLowerReceivedInput](TConstArrayView<FModularTestUnresolvedPluginRef> Inputs, TFunction<void(TArray<TModularTestResolutionResult<HandleType>>)> OnComplete, TFunction<bool()>)
			{
				++LowerCalls;
				bLowerReceivedInput = Inputs.Num() == 1 && Inputs[0] == Input;
				TArray<TModularTestResolutionResult<HandleType>> Results;
				if (TestCase.bLowerSucceeds)
				{
					Results.Add({ Input, MakeValue(SuccessHandle) });
				}
				OnComplete(MoveTemp(Results));
			};

			UE::MTF::Private::FModularTestResolverMethod<HandleType> InvokeMethod;
			if constexpr (std::is_same_v<HandleType, IModularTestResolvedPluginHandle>)
			{
				FirstResolver->OnResolvePlugins = FirstHandler;
				LowerResolver->OnResolvePlugins = LowerHandler;
				InvokeMethod = &IModularTestResolver::ResolvePlugins;
			}
			else
			{
				FirstResolver->OnResolvePluginTestConfigs = FirstHandler;
				LowerResolver->OnResolvePluginTestConfigs = LowerHandler;
				InvokeMethod = &IModularTestResolver::ResolvePluginTestConfigs;
			}

			TSharedRef<UE::MTF::Private::TResolverWaterfallState<HandleType>> State = MakeShared<UE::MTF::Private::TResolverWaterfallState<HandleType>>();
			State->Resolvers = { &FirstResolver.Get(), &LowerResolver.Get() };
			State->PendingInputs = { Input };
			State->InvokeResolver = InvokeMethod;
			State->OnComplete = [&CompletionCalls, &CompletedResults](TArray<TModularTestResolutionResult<HandleType>> Results)
			{
				++CompletionCalls;
				CompletedResults = MoveTemp(Results);
			};

			UE::MTF::Private::AdvanceResolverWaterfall<HandleType>(State);
			Test->AssertEqual_Int(Context + TEXT(": preferred provider is invoked once"), FirstCalls, 1);
			Test->AssertTrue(Context + TEXT(": preferred provider receives the requested input"), bFirstReceivedInput);
			Test->AssertEqual_Int(Context + TEXT(": lower provider is invoked only when fallback is allowed"), LowerCalls, TestCase.bAllowFallback ? 1 : 0);
			if (TestCase.bAllowFallback)
			{
				Test->AssertTrue(Context + TEXT(": deferred input reaches the lower provider"), bLowerReceivedInput);
			}

			Test->AssertEqual_Int(Context + TEXT(": waterfall completes exactly once"), CompletionCalls, 1);
			TEST_REQUIRE_EQUAL_INT(*(Context + TEXT(": one terminal result is returned")), CompletedResults.Num(), 1);
			const TModularTestResolutionResult<HandleType>& Result = CompletedResults[0];
			Test->AssertTrue(Context + TEXT(": result identifies the requested input"), Result.UnresolvedName == Input);
			if (TestCase.bAllowFallback && TestCase.bLowerSucceeds)
			{
				TEST_REQUIRE_TRUE(*(Context + TEXT(": lower success replaces the deferred error")), Result.HandleOrError.HasValue());
				Test->AssertTrue(Context + TEXT(": result retains the lower provider's handle"), Result.HandleOrError.GetValue() == SuccessHandle);
			}
			else
			{
				TEST_REQUIRE_TRUE(*(Context + TEXT(": unresolved input retains its error")), Result.HandleOrError.HasError());
				Test->AssertEqual_String(Context + TEXT(": original diagnostic is returned"), Result.HandleOrError.GetError().ToString(), OriginalDiagnostic);
			}
		}
	}
}

void USelfTest_ResolverFallback::RunTest_Implementation(UModularTestSuite* Suite)
{
	using namespace UE::MTF::SelfTests;

	const TSharedRef<FMTFSelfTestFallbackHandle> Handle = MakeShared<FMTFSelfTestFallbackHandle>();
	CheckMTFResolverFallback<IModularTestResolvedPluginHandle>(this, TEXT("Plugin"), Handle);
	CheckMTFResolverFallback<IModularTestResolvedConfigHandle>(this, TEXT("Config"), Handle);
}

namespace UE::MTF::SelfTests
{
	class FMTFSelfTestReadinessResolver : public FMTFSelfTestFallbackResolver
	{
	public:
		bool IsEnabled() const override { return bEnabled; }
		bool IsReady() const override { return bReady; }

		bool bEnabled = true;
		bool bReady = false;
	};

	// WaitForResolversReady polls every registered+enabled resolver, not just this test's own probe - without
	// isolating the ambient set, a real resolver (eg FVkEditorModularTestResolver, unready without a Valkyrie
	// login) would silently block these tests in an environment where one happens to be registered.
	struct FMTFSelfTestResolverIsolation
	{
		FMTFSelfTestResolverIsolation()
		{
			SavedResolvers = IModularFeatures::Get().GetModularFeatureImplementations<IModularTestResolver>(IModularTestResolver::FeatureName);
			for (IModularTestResolver* Resolver : SavedResolvers)
			{
				IModularFeatures::Get().UnregisterModularFeature(IModularTestResolver::FeatureName, Resolver);
			}
		}

		~FMTFSelfTestResolverIsolation()
		{
			for (IModularTestResolver* Resolver : SavedResolvers)
			{
				IModularFeatures::Get().RegisterModularFeature(IModularTestResolver::FeatureName, Resolver);
			}
		}

		TArray<IModularTestResolver*> SavedResolvers;
	};

	struct FMTFSelfTestReadinessProbe
	{
		FMTFSelfTestReadinessProbe()
		{
			IModularFeatures::Get().RegisterModularFeature(IModularTestResolver::FeatureName, &Resolver.Get());
		}

		~FMTFSelfTestReadinessProbe()
		{
			Unregister();
		}

		void Unregister()
		{
			if (bRegistered)
			{
				IModularFeatures::Get().UnregisterModularFeature(IModularTestResolver::FeatureName, &Resolver.Get());
				bRegistered = false;
			}
		}

		// Declared first so it isolates before Resolver registers, and restores after Resolver is unregistered.
		FMTFSelfTestResolverIsolation Isolation;
		TSharedRef<FMTFSelfTestReadinessResolver> Resolver = MakeShared<FMTFSelfTestReadinessResolver>();
		int32 ReadyCalls = 0;
		bool bCancelled = false;
		bool bRegistered = true;
	};

	enum class EMTFSelfTestReadinessTransition : uint8
	{
		Ready,
		Disabled,
		Unregistered,
		Cancelled,
	};

	void CheckDeferredResolverReadiness(UModularTest* Test, EMTFSelfTestReadinessTransition Transition, TFunction<void()> Done)
	{
		const TSharedRef<FMTFSelfTestReadinessProbe> Probe = MakeShared<FMTFSelfTestReadinessProbe>();

		UE::MTF::Private::WaitForResolversReady(
			[Probe]() { ++Probe->ReadyCalls; },
			[Probe]() { return Probe->bCancelled; });

		Test->AssertEqual_Int(TEXT("Waiting does not complete before a transition"), Probe->ReadyCalls, 0);

		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([TestWeak = TWeakObjectPtr<UModularTest>(Test), Probe, Transition, Done = MoveTemp(Done), bTransitioned = false](float) mutable
		{
			UModularTest* Test = TestWeak.Get();
			if (!Test)
			{
				return false;
			}

			if (!bTransitioned)
			{
				Test->AssertEqual_Int(TEXT("An unready resolver still blocks on the next tick"), Probe->ReadyCalls, 0);

				switch (Transition)
				{
				case EMTFSelfTestReadinessTransition::Ready: Probe->Resolver->bReady = true; break;
				case EMTFSelfTestReadinessTransition::Disabled: Probe->Resolver->bEnabled = false; break;
				case EMTFSelfTestReadinessTransition::Unregistered: Probe->Unregister(); break;
				case EMTFSelfTestReadinessTransition::Cancelled:
					// Also flip Resolver->bReady so the ONLY thing that could still fire OnReady is a broken cancellation check.
					Probe->Resolver->bReady = true;
					Probe->bCancelled = true;
					break;
				}

				bTransitioned = true;
				return true;
			}

			const int32 ExpectedReadyCalls = Transition == EMTFSelfTestReadinessTransition::Cancelled ? 0 : 1;
			Test->AssertEqual_Int(TEXT("The wait resolves exactly once, or not at all if cancelled"), Probe->ReadyCalls, ExpectedReadyCalls);

			Probe->Unregister();
			Done();
			return false;
		}));
	}
}

void USelfTest_ResolverReadiness_Spec::Define()
{
	using namespace UE::MTF::SelfTests;

	It(TEXT("resolvers are ready by default"), [this]()
	{
		const TSharedRef<FMTFSelfTestFallbackResolver> Resolver = MakeShared<FMTFSelfTestFallbackResolver>();
		TEST_ASSERT_TRUE(TEXT("Existing resolvers need no readiness override"), Resolver->IsReady());
	});

	It(TEXT("a ready resolver resolves the wait synchronously"), [this]()
	{
		const TSharedRef<FMTFSelfTestReadinessProbe> Probe = MakeShared<FMTFSelfTestReadinessProbe>();
		Probe->Resolver->bReady = true;

		UE::MTF::Private::WaitForResolversReady([Probe]() { ++Probe->ReadyCalls; });
		TEST_ASSERT_EQUAL_INT(TEXT("A ready resolver resolves the wait immediately, with no ticker"), Probe->ReadyCalls, 1);
	});

	LatentIt(TEXT("waits until an unready resolver becomes ready"), [this](TFunction<void()> Done)
	{
		CheckDeferredResolverReadiness(this, EMTFSelfTestReadinessTransition::Ready, MoveTemp(Done));
	});

	LatentIt(TEXT("disabling an unready resolver releases the wait"), [this](TFunction<void()> Done)
	{
		CheckDeferredResolverReadiness(this, EMTFSelfTestReadinessTransition::Disabled, MoveTemp(Done));
	});

	LatentIt(TEXT("unregistering an unready resolver releases the wait"), [this](TFunction<void()> Done)
	{
		CheckDeferredResolverReadiness(this, EMTFSelfTestReadinessTransition::Unregistered, MoveTemp(Done));
	});

	LatentIt(TEXT("cancelling while waiting releases the wait without resolving it"), [this](TFunction<void()> Done)
	{
		CheckDeferredResolverReadiness(this, EMTFSelfTestReadinessTransition::Cancelled, MoveTemp(Done));
	});
}

void USelfTest_ExternalSessionRoleSpec::RunTest_Implementation(UModularTestSuite* Suite)
{
	FMTFEnvBuilder Builder;
	Builder.RequireServer();
	Builder.RequireClient().WithExternalSession().WithOnlineServices();

	const TArray<FMTFRoleSpec>& Roles = Builder.GetRoles();
	const FMTFRoleSpec& ServerSpec = Roles[0];
	const FMTFRoleSpec& ClientSpec = Roles[1];

	AssertTrue(TEXT("Server spec defaults to framework session authority"), ServerSpec.GetSessionAuthority() == EMTFSessionAuthority::Framework);
	AssertFalse(TEXT("Server spec defaults to no online services"), ServerSpec.UsesOnlineServices());
	AssertTrue(TEXT("Client spec records external session authority"), ClientSpec.GetSessionAuthority() == EMTFSessionAuthority::External);
	AssertTrue(TEXT("Client spec records online services"), ClientSpec.UsesOnlineServices());

	const FMTFResolvedRoleConfig ResolvedServer = UE::MTF::E2E::ResolveMTFRoleConfigWithInputs(ServerSpec, FMTFCmdlineDefaults(), FMTFContentDefaults(), nullptr);
	const FMTFResolvedRoleConfig ResolvedClient = UE::MTF::E2E::ResolveMTFRoleConfigWithInputs(ClientSpec, FMTFCmdlineDefaults(), FMTFContentDefaults(), nullptr);

	AssertTrue(TEXT("Resolved server config stays framework-owned"), ResolvedServer.SessionAuthority == EMTFSessionAuthority::Framework);
	AssertFalse(TEXT("Resolved server config stays offline"), ResolvedServer.bOnlineServices);
	AssertTrue(TEXT("Resolved client config carries external session authority"), ResolvedClient.SessionAuthority == EMTFSessionAuthority::External);
	AssertTrue(TEXT("Resolved client config carries online services"), ResolvedClient.bOnlineServices);
	AssertFalse(TEXT("Resolution still fills a default map"), ResolvedClient.Map.IsEmpty());
}

void USelfTest_RoleLaunchStateFold::RunTest_Implementation(UModularTestSuite* Suite)
{
	const FGuid BaseGuid = FGuid::NewDeterministicGuid(TEXT("MTFSelfTest.RoleLaunchStateFold"));

	FMTFResolvedRoleConfig DefaultServer;
	FMTFResolvedRoleConfig DefaultClient;

	FMTFResolvedRoleConfig ExternalClient;
	ExternalClient.SessionAuthority = EMTFSessionAuthority::External;

	FMTFResolvedRoleConfig OnlineClient;
	OnlineClient.bOnlineServices = true;

	FMTFResolvedRoleConfig RenderingClient;
	RenderingClient.bRendering = true;

	TArray<const FMTFResolvedRoleConfig*> DefaultPair;
	DefaultPair.Add(&DefaultClient);
	DefaultPair.Add(&DefaultClient);

	TArray<const FMTFResolvedRoleConfig*> ExternalAtZero;
	ExternalAtZero.Add(&ExternalClient);
	ExternalAtZero.Add(&DefaultClient);

	TArray<const FMTFResolvedRoleConfig*> ExternalAtOne;
	ExternalAtOne.Add(&DefaultClient);
	ExternalAtOne.Add(&ExternalClient);

	TArray<const FMTFResolvedRoleConfig*> OnlineAtZero;
	OnlineAtZero.Add(&OnlineClient);
	OnlineAtZero.Add(&DefaultClient);

	TArray<const FMTFResolvedRoleConfig*> RenderingAtZero;
	RenderingAtZero.Add(&RenderingClient);
	RenderingAtZero.Add(&DefaultClient);

	const FGuid DefaultGuid = UE::MTF::E2E::FoldRoleLaunchStateIntoConfigGuid(BaseGuid, DefaultServer, DefaultPair);
	const FGuid ExternalAtZeroGuid = UE::MTF::E2E::FoldRoleLaunchStateIntoConfigGuid(BaseGuid, DefaultServer, ExternalAtZero);

	// The fold reads spec-declared state only, so the default topology holds its identity even when cooked-exe cmdline overrides are ambient; folding those would orphan the pre-spawn pair.
	AssertTrue(TEXT("Default launch state leaves the claim identity unchanged"), DefaultGuid == BaseGuid);

	AssertTrue(TEXT("Folding is deterministic"), UE::MTF::E2E::FoldRoleLaunchStateIntoConfigGuid(BaseGuid, DefaultServer, ExternalAtZero) == ExternalAtZeroGuid);
	AssertTrue(TEXT("An external-session client changes the claim identity"), ExternalAtZeroGuid != DefaultGuid);
	AssertTrue(TEXT("Moving the external role to another slot changes the claim identity"), UE::MTF::E2E::FoldRoleLaunchStateIntoConfigGuid(BaseGuid, DefaultServer, ExternalAtOne) != ExternalAtZeroGuid);
	AssertTrue(TEXT("Online services alone change the claim identity"), UE::MTF::E2E::FoldRoleLaunchStateIntoConfigGuid(BaseGuid, DefaultServer, OnlineAtZero) != DefaultGuid);

	// A prewarmed slot spawned under -NullRHI stamps the default identity, so a rendering role must not fold to it.
	AssertTrue(TEXT("A rendering client alone changes the claim identity"), UE::MTF::E2E::FoldRoleLaunchStateIntoConfigGuid(BaseGuid, DefaultServer, RenderingAtZero) != DefaultGuid);
	AssertTrue(TEXT("A rendering client is distinct from an online-services client"), UE::MTF::E2E::FoldRoleLaunchStateIntoConfigGuid(BaseGuid, DefaultServer, RenderingAtZero) != UE::MTF::E2E::FoldRoleLaunchStateIntoConfigGuid(BaseGuid, DefaultServer, OnlineAtZero));

	FMTFResolvedRoleConfig ExternalServer;
	ExternalServer.SessionAuthority = EMTFSessionAuthority::External;

	AssertTrue(TEXT("An external-session server changes the claim identity"), UE::MTF::E2E::FoldRoleLaunchStateIntoConfigGuid(BaseGuid, ExternalServer, DefaultPair) != DefaultGuid);

	FMTFResolvedRoleConfig StandaloneClient;
	StandaloneClient.WorkerExecutable = TEXT("Cooked/StandaloneWorkerClient.exe");

	FMTFResolvedRoleConfig BaseDirClient;
	BaseDirClient.WorkerBaseDir = TEXT("Cooked/Staged");

	TArray<const FMTFResolvedRoleConfig*> StandaloneAtZero;
	StandaloneAtZero.Add(&StandaloneClient);
	StandaloneAtZero.Add(&DefaultClient);

	TArray<const FMTFResolvedRoleConfig*> BaseDirAtZero;
	BaseDirAtZero.Add(&BaseDirClient);
	BaseDirAtZero.Add(&DefaultClient);

	AssertTrue(TEXT("A spec-declared worker binary changes the claim identity"), UE::MTF::E2E::FoldRoleLaunchStateIntoConfigGuid(BaseGuid, DefaultServer, StandaloneAtZero) != DefaultGuid);
	AssertTrue(TEXT("A spec-declared base dir changes the claim identity"), UE::MTF::E2E::FoldRoleLaunchStateIntoConfigGuid(BaseGuid, DefaultServer, BaseDirAtZero) != DefaultGuid);

	const TArray<FString> NoClientArgs = { FString(), FString() };
	const TArray<FString> ArgsAtZero = { TEXT("-SomeSuiteFlag"), FString() };
	const TArray<FString> ArgsAtOne = { FString(), TEXT("-SomeSuiteFlag") };

	const FGuid ServerFlagGuid = UE::MTF::E2E::FoldExtraWorkerArgsIntoConfigGuid(BaseGuid, TEXT("-SomeSuiteFlag"), NoClientArgs);

	AssertTrue(TEXT("All-empty extra args leave the claim identity unchanged"), UE::MTF::E2E::FoldExtraWorkerArgsIntoConfigGuid(BaseGuid, FString(), NoClientArgs) == BaseGuid);
	AssertTrue(TEXT("Extra server args change the claim identity"), ServerFlagGuid != BaseGuid);
	AssertTrue(TEXT("Extra client args change the claim identity"), UE::MTF::E2E::FoldExtraWorkerArgsIntoConfigGuid(BaseGuid, FString(), ArgsAtZero) != BaseGuid);
	AssertTrue(TEXT("Moving extra args to another client changes the claim identity"), UE::MTF::E2E::FoldExtraWorkerArgsIntoConfigGuid(BaseGuid, FString(), ArgsAtZero) != UE::MTF::E2E::FoldExtraWorkerArgsIntoConfigGuid(BaseGuid, FString(), ArgsAtOne));
	AssertTrue(TEXT("Extra args at a non-zero client index alone change the claim identity"), UE::MTF::E2E::FoldExtraWorkerArgsIntoConfigGuid(BaseGuid, FString(), ArgsAtOne) != BaseGuid);
	AssertTrue(TEXT("Different extra-arg content produces a different claim identity"), UE::MTF::E2E::FoldExtraWorkerArgsIntoConfigGuid(BaseGuid, TEXT("-FlagA"), NoClientArgs) != UE::MTF::E2E::FoldExtraWorkerArgsIntoConfigGuid(BaseGuid, TEXT("-FlagB"), NoClientArgs));
	AssertTrue(TEXT("Server and client extra args with the same content fold differently"), ServerFlagGuid != UE::MTF::E2E::FoldExtraWorkerArgsIntoConfigGuid(BaseGuid, FString(), ArgsAtZero));
	AssertTrue(TEXT("Extra-args folding is deterministic"), UE::MTF::E2E::FoldExtraWorkerArgsIntoConfigGuid(BaseGuid, TEXT("-SomeSuiteFlag"), NoClientArgs) == ServerFlagGuid);

	const UModularTestSuite* HooksSuite = GetDefault<UMTFAcc_SuiteHooks_Suite>();

	FGuid ExpectedIdentity = UE::MTF::FoldTimeoutStateIntoConfigGuid(HooksSuite->GetWorkerConfigurationGuid());
	ExpectedIdentity = UE::MTF::E2E::FoldRoleLaunchStateIntoConfigGuid(ExpectedIdentity, DefaultServer, DefaultPair);
	ExpectedIdentity = UE::MTF::E2E::FoldExtraWorkerArgsIntoConfigGuid(ExpectedIdentity, HooksSuite->GetExtraServerCmdlineArgs(), { HooksSuite->GetExtraClientCmdlineArgs(0), HooksSuite->GetExtraClientCmdlineArgs(1) });

	AssertTrue(TEXT("The suite claim identity composes the three folds"), UE::MTF::E2E::ComputeSuiteClaimIdentity(HooksSuite, DefaultServer, DefaultPair) == ExpectedIdentity);
	AssertTrue(TEXT("A null suite folds the claim identity from the null guid"), UE::MTF::E2E::ComputeSuiteClaimIdentity(nullptr, DefaultServer, DefaultPair) == UE::MTF::FoldTimeoutStateIntoConfigGuid(FGuid()));
}

FString USelfTest_BasicAssertions::GetTags_Implementation() const
{
	return TEXT("[Smoke]");
}

void USelfTest_BasicAssertions::RunTest_Implementation(UModularTestSuite* Suite)
{
	AssertTrue(TEXT("2 + 2 == 4"), 2 + 2 == 4);
	AssertFalse(TEXT("1 == 2 is false"), 1 == 2);
	AssertEqual_Int(TEXT("Int equality"), 42, 42);
	AssertEqual_Float(TEXT("Float equality"), 1.0f, 1.0f);
	AssertEqual_Name(TEXT("Name equality"), NAME_None, NAME_None);
}

FString USelfTest_RequiredPluginGate::GetTags_Implementation() const
{
	return TEXT("[Smoke]");
}

void USelfTest_RequiredPluginGate::RunTest_Implementation(UModularTestSuite* Suite)
{
	AssertFalse(TEXT("An undiscovered plugin is refused by this host"), UE::MTF::GetHostRefusalReason(TEXT("ModularTestFramework_NoSuchPlugin")).IsEmpty());
	AssertTrue(TEXT("This host can load the running companion"), UE::MTF::GetHostRefusalReason(TEXT("ModularTestFrameworkTests")).IsEmpty());

	FString BlockingReason;
	AssertTrue(TEXT("The running companion's required plugins are all available"), UE::MTF::MountRequiredPlugins(TEXT("ModularTestFrameworkTests"), &BlockingReason));
	AssertTrue(TEXT("Nothing blocked the running companion"), BlockingReason.IsEmpty());
}

void USelfTest_DependencyMountPlan_Spec::Define()
{
	struct FScopedContentPreparer : IModularTestContentPreparer
	{
		FScopedContentPreparer()
		{
			IModularFeatures::Get().RegisterModularFeature(FeatureName, this);
		}

		~FScopedContentPreparer()
		{
			IModularFeatures::Get().UnregisterModularFeature(FeatureName, this);
		}

		bool PrepareTestCompanion(const IPlugin& Plugin, FString& OutError) override
		{
			PreparedPlugins.Add(Plugin.GetName());
			OutError = Error;
			return bSucceeds;
		}

		void ReleaseTestCompanion(const IPlugin& Plugin) override
		{
			ReleasedPlugins.Add(Plugin.GetName());
		}

		TArray<FString> PreparedPlugins;
		TArray<FString> ReleasedPlugins;
		FString Error;
		bool bSucceeds = true;
	};

	Describe(TEXT("Requested companion content preparation"), [this]()
	{
		It(TEXT("runs only when requested and supports repeat preparation of that companion"), [this]()
		{
			FScopedContentPreparer Preparer;
			const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("ModularTestFrameworkTests"));
			TEST_REQUIRE_TRUE(TEXT("Running companion exists"), Plugin.IsValid());
			TEST_ASSERT_TRUE(TEXT("Registering a provider does not prepare anything"), Preparer.PreparedPlugins.IsEmpty());

			FString Error;
			TEST_ASSERT_TRUE(TEXT("First preparation succeeds"), UE::MTF::PrepareTestCompanionContent(*Plugin, Error));
			TEST_ASSERT_TRUE(TEXT("Repeated preparation succeeds"), UE::MTF::PrepareTestCompanionContent(*Plugin, Error));
			TEST_REQUIRE_EQUAL_INT(TEXT("Exactly two explicit calls"), Preparer.PreparedPlugins.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("Only the requested companion is passed"), Preparer.PreparedPlugins[0], Plugin->GetName());
			TEST_ASSERT_EQUAL_STRING(TEXT("Repeat names the same companion"), Preparer.PreparedPlugins[1], Plugin->GetName());
		});

		It(TEXT("propagates a preparation failure and does not invoke later providers"), [this]()
		{
			FScopedContentPreparer First;
			FScopedContentPreparer Second;

			// Modular features have no registration-order guarantee. Test short-circuiting
			// in the actual dispatch order rather than imposing an unrelated ordering policy.
			const TArray<IModularTestContentPreparer*> Registered = IModularFeatures::Get()
				.GetModularFeatureImplementations<IModularTestContentPreparer>(IModularTestContentPreparer::FeatureName);
			const bool bFirstRunsFirst = Registered.IndexOfByKey(&First) < Registered.IndexOfByKey(&Second);
			FScopedContentPreparer& Failing = bFirstRunsFirst ? First : Second;
			FScopedContentPreparer& Later = bFirstRunsFirst ? Second : First;
			Failing.bSucceeds = false;
			Failing.Error = TEXT("fixture import is not ready");

			const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("ModularTestFrameworkTests"));
			TEST_REQUIRE_TRUE(TEXT("Running companion exists"), Plugin.IsValid());

			FString Error;
			TEST_ASSERT_FALSE(TEXT("Failure reaches the caller"), UE::MTF::PrepareTestCompanionContent(*Plugin, Error));
			TEST_ASSERT_EQUAL_STRING(TEXT("Original reason is preserved"), Error, Failing.Error);
			TEST_ASSERT_TRUE(TEXT("Later provider is not called"), Later.PreparedPlugins.IsEmpty());
		});

		It(TEXT("names the companion when a rejecting provider supplies no diagnostic"), [this]()
		{
			FScopedContentPreparer Failing;
			Failing.bSucceeds = false;
			const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("ModularTestFrameworkTests"));
			TEST_REQUIRE_TRUE(TEXT("Running companion exists"), Plugin.IsValid());

			FString Error;
			TEST_ASSERT_FALSE(TEXT("Failure reaches the caller"), UE::MTF::PrepareTestCompanionContent(*Plugin, Error));
			TEST_ASSERT_TRUE(TEXT("Fallback identifies the companion"), Error.Contains(Plugin->GetName()));
		});

		It(TEXT("unregisters providers and clears an earlier failure on success"), [this]()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			const int32 OriginalCount = Features.GetModularFeatureImplementationCount(IModularTestContentPreparer::FeatureName);
			{
				FScopedContentPreparer Preparer;
				TEST_ASSERT_EQUAL_INT(TEXT("Scoped provider is registered"), Features.GetModularFeatureImplementationCount(IModularTestContentPreparer::FeatureName), OriginalCount + 1);
			}

			TEST_ASSERT_EQUAL_INT(TEXT("Scoped provider is removed"), Features.GetModularFeatureImplementationCount(IModularTestContentPreparer::FeatureName), OriginalCount);

			const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("ModularTestFrameworkTests"));
			TEST_REQUIRE_TRUE(TEXT("Running companion exists"), Plugin.IsValid());
			FString Error(TEXT("earlier failure"));
			TEST_ASSERT_TRUE(TEXT("Preparation succeeds after unregister"), UE::MTF::PrepareTestCompanionContent(*Plugin, Error));
			TEST_ASSERT_TRUE(TEXT("Earlier error is cleared"), Error.IsEmpty());
		});

		It(TEXT("runs every registered provider's release, independent of preparation"), [this]()
		{
			FScopedContentPreparer Preparer;
			const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("ModularTestFrameworkTests"));
			TEST_REQUIRE_TRUE(TEXT("Running companion exists"), Plugin.IsValid());
			TEST_ASSERT_TRUE(TEXT("Registering a provider does not release anything"), Preparer.ReleasedPlugins.IsEmpty());

			UE::MTF::ReleaseTestCompanionContent(*Plugin);
			UE::MTF::ReleaseTestCompanionContent(*Plugin);
			TEST_REQUIRE_EQUAL_INT(TEXT("Exactly two release calls"), Preparer.ReleasedPlugins.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("Only the requested companion is passed"), Preparer.ReleasedPlugins[0], Plugin->GetName());
			TEST_ASSERT_TRUE(TEXT("Never prepared is not a precondition"), Preparer.PreparedPlugins.IsEmpty());
		});
	});

	auto MakeFacts = [](bool bExplicitlyLoaded, TArray<FString> Dependencies)
	{
		UE::MTF::FMTFPluginMountFacts Facts;
		Facts.bDiscovered = true;
		Facts.bExplicitlyLoaded = bExplicitlyLoaded;
		Facts.RequiredDependencies = MoveTemp(Dependencies);

		return Facts;
	};

	auto PlanFrom = [](const TMap<FString, UE::MTF::FMTFPluginMountFacts>& Graph)
	{
		return UE::MTF::PlanDependencyMounts(TEXT("Root"), [&Graph](const FString& LookupName) { return Graph.FindRef(LookupName); });
	};

	Describe(TEXT("Dependency mount plan"), [this, MakeFacts, PlanFrom]()
	{
		It(TEXT("mounts a dependency chain leaf-first and leaves the root to the caller"), [this, MakeFacts, PlanFrom]()
		{
			TMap<FString, UE::MTF::FMTFPluginMountFacts> Graph;
			Graph.Add(TEXT("Root"), MakeFacts(true, { TEXT("Mid") }));
			Graph.Add(TEXT("Mid"), MakeFacts(true, { TEXT("Leaf") }));
			Graph.Add(TEXT("Leaf"), MakeFacts(true, {}));

			const UE::MTF::FMTFDependencyMountPlan Plan = PlanFrom(Graph);

			TEST_ASSERT_TRUE(TEXT("Nothing blocked"), Plan.BlockingReason.IsEmpty());
			TEST_REQUIRE_EQUAL_INT(TEXT("Two steps, root excluded"), Plan.Steps.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("Leaf mounts first"), Plan.Steps[0].PluginName, TEXT("Leaf"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Mid mounts second"), Plan.Steps[1].PluginName, TEXT("Mid"));
			TEST_ASSERT_TRUE(TEXT("Leaf carries no skip reason"), Plan.Steps[0].SkipReason.IsEmpty());
		});

		It(TEXT("treats an already-enabled plain dependency as satisfied"), [this, MakeFacts, PlanFrom]()
		{
			TMap<FString, UE::MTF::FMTFPluginMountFacts> Graph;
			Graph.Add(TEXT("Root"), MakeFacts(true, { TEXT("PlainDep") }));

			UE::MTF::FMTFPluginMountFacts PlainDep = MakeFacts(false, {});
			PlainDep.bEnabled = true;
			Graph.Add(TEXT("PlainDep"), PlainDep);

			const UE::MTF::FMTFDependencyMountPlan Plan = PlanFrom(Graph);

			TEST_ASSERT_TRUE(TEXT("Nothing blocked"), Plan.BlockingReason.IsEmpty());
			TEST_ASSERT_TRUE(TEXT("An enabled plain dependency needs no step"), Plan.Steps.IsEmpty());
		});

		It(TEXT("skips an ExplicitlyLoaded dependency this host cannot load and names the real reason"), [this, MakeFacts, PlanFrom]()
		{
			TMap<FString, UE::MTF::FMTFPluginMountFacts> Graph;
			Graph.Add(TEXT("Root"), MakeFacts(true, { TEXT("Unloadable"), TEXT("Loadable") }));

			UE::MTF::FMTFPluginMountFacts Unloadable = MakeFacts(true, {});
			Unloadable.HostRefusalReason = TEXT("is absent from its own SupportedPrograms list, so program host 'SomeHub' can never load it");
			Graph.Add(TEXT("Unloadable"), Unloadable);
			Graph.Add(TEXT("Loadable"), MakeFacts(true, {}));

			const UE::MTF::FMTFDependencyMountPlan Plan = PlanFrom(Graph);

			TEST_ASSERT_TRUE(TEXT("An unloadable ExplicitlyLoaded dependency does not block the root"), Plan.BlockingReason.IsEmpty());
			TEST_REQUIRE_EQUAL_INT(TEXT("Both dependencies planned"), Plan.Steps.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("Unloadable dependency comes first"), Plan.Steps[0].PluginName, TEXT("Unloadable"));
			TEST_ASSERT_TRUE(TEXT("Skip reason names the host, not a missing dependency"), Plan.Steps[0].SkipReason.Contains(TEXT("SupportedPrograms")));
			TEST_ASSERT_TRUE(TEXT("The loadable sibling still mounts"), Plan.Steps[1].SkipReason.IsEmpty());
		});

		It(TEXT("blocks on a plain dependency this host cannot enable and reports the host's reason"), [this, MakeFacts, PlanFrom]()
		{
			TMap<FString, UE::MTF::FMTFPluginMountFacts> Graph;
			Graph.Add(TEXT("Root"), MakeFacts(true, { TEXT("PlainDep") }));

			UE::MTF::FMTFPluginMountFacts PlainDep = MakeFacts(false, {});
			PlainDep.HostRefusalReason = TEXT("is absent from its own SupportedPrograms list, so program host 'SomeHub' can never load it");
			Graph.Add(TEXT("PlainDep"), PlainDep);

			const UE::MTF::FMTFDependencyMountPlan Plan = PlanFrom(Graph);

			TEST_REQUIRE_FALSE(TEXT("Root is blocked"), Plan.BlockingReason.IsEmpty());
			TEST_ASSERT_TRUE(TEXT("Reason names the dependency"), Plan.BlockingReason.Contains(TEXT("PlainDep")));
			TEST_ASSERT_TRUE(TEXT("Reason names the host limit, not a config oversight"), Plan.BlockingReason.Contains(TEXT("SupportedPrograms")));
			TEST_ASSERT_TRUE(TEXT("Nothing planned"), Plan.Steps.IsEmpty());
		});

		It(TEXT("blocks on an undiscovered dependency"), [this, MakeFacts, PlanFrom]()
		{
			TMap<FString, UE::MTF::FMTFPluginMountFacts> Graph;
			Graph.Add(TEXT("Root"), MakeFacts(true, { TEXT("Absent") }));

			const UE::MTF::FMTFDependencyMountPlan Plan = PlanFrom(Graph);

			TEST_REQUIRE_FALSE(TEXT("Root is blocked"), Plan.BlockingReason.IsEmpty());
			TEST_ASSERT_TRUE(TEXT("Reason names the dependency"), Plan.BlockingReason.Contains(TEXT("Absent")));
			TEST_ASSERT_TRUE(TEXT("Reason says undiscovered"), Plan.BlockingReason.Contains(TEXT("not discovered")));
		});

		It(TEXT("resolves a dependency cycle instead of recursing forever"), [this, MakeFacts, PlanFrom]()
		{
			TMap<FString, UE::MTF::FMTFPluginMountFacts> Graph;
			Graph.Add(TEXT("Root"), MakeFacts(true, { TEXT("First") }));
			Graph.Add(TEXT("First"), MakeFacts(true, { TEXT("Second") }));
			Graph.Add(TEXT("Second"), MakeFacts(true, { TEXT("First") }));

			const UE::MTF::FMTFDependencyMountPlan Plan = PlanFrom(Graph);

			TEST_ASSERT_TRUE(TEXT("Nothing blocked"), Plan.BlockingReason.IsEmpty());
			TEST_REQUIRE_EQUAL_INT(TEXT("Each cycle member planned once"), Plan.Steps.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("Second mounts first"), Plan.Steps[0].PluginName, TEXT("Second"));
			TEST_ASSERT_EQUAL_STRING(TEXT("First mounts second"), Plan.Steps[1].PluginName, TEXT("First"));
		});

		It(TEXT("resolves a root that depends on itself"), [this, MakeFacts, PlanFrom]()
		{
			TMap<FString, UE::MTF::FMTFPluginMountFacts> Graph;
			Graph.Add(TEXT("Root"), MakeFacts(true, { TEXT("Root") }));

			const UE::MTF::FMTFDependencyMountPlan Plan = PlanFrom(Graph);

			TEST_ASSERT_TRUE(TEXT("Nothing blocked"), Plan.BlockingReason.IsEmpty());
			TEST_ASSERT_TRUE(TEXT("The root is never its own step"), Plan.Steps.IsEmpty());
		});

		It(TEXT("names the blocking dependency as data alongside the phrased reason"), [this, MakeFacts, PlanFrom]()
		{
			TMap<FString, UE::MTF::FMTFPluginMountFacts> Graph;
			Graph.Add(TEXT("Root"), MakeFacts(true, { TEXT("PlainDep") }));
			Graph.Add(TEXT("PlainDep"), MakeFacts(false, {}));

			const UE::MTF::FMTFDependencyMountPlan Plan = PlanFrom(Graph);

			TEST_REQUIRE_FALSE(TEXT("Root is blocked"), Plan.BlockingReason.IsEmpty());
			TEST_ASSERT_EQUAL_STRING(TEXT("Blocking dependency carried as data"), Plan.BlockingPluginName, TEXT("PlainDep"));
		});
	});

	Describe(TEXT("Loadability tier"), [this]()
	{
		It(TEXT("classifies a mountable fixture as MountNow"), [this]()
		{
			const UE::MTF::FMTFLoadabilityInfo Info = UE::MTF::ComputeLoadabilityTier(TEXT("ModularTestUnmountFixture"));

			TEST_ASSERT_TRUE(TEXT("Fixture is mountable in-process"), Info.Tier == UE::MTF::EMTFLoadabilityTier::MountNow);
			TEST_ASSERT_TRUE(TEXT("MountNow carries no reason"), Info.ReasonText.IsEmpty());
			TEST_ASSERT_EQUAL_STRING(TEXT("Info names the root"), Info.RootPluginName, TEXT("ModularTestUnmountFixture"));
		});

		It(TEXT("classifies an undiscovered plugin as Unavailable with the reason"), [this]()
		{
			const UE::MTF::FMTFLoadabilityInfo Info = UE::MTF::ComputeLoadabilityTier(TEXT("SelfTest_NoSuchPlugin"));

			TEST_ASSERT_TRUE(TEXT("Undiscovered is Unavailable"), Info.Tier == UE::MTF::EMTFLoadabilityTier::Unavailable);
			TEST_ASSERT_TRUE(TEXT("Reason says undiscovered"), Info.ReasonText.Contains(TEXT("not discovered")));
		});

		It(TEXT("reports no boot-time requirement for a Default-phase fixture"), [this]()
		{
			FString EarlyModule;

			TEST_ASSERT_FALSE(TEXT("Default-phase fixture mounts after init"), UE::MTF::RequiresBootTimeLoad(TEXT("ModularTestUnmountFixture"), &EarlyModule));
			TEST_ASSERT_TRUE(TEXT("No early module named"), EarlyModule.IsEmpty());
		});
	});

	Describe(TEXT("Mounted module verification"), [this]()
	{
		It(TEXT("confirms a mounted fixture's modules are loaded and rejects an absent plugin"), [this]()
		{
			FString BlockingReason;
			TEST_REQUIRE_TRUE(TEXT("Fixture dependency mount succeeds"), UE::MTF::MountRequiredPlugins(TEXT("ModularTestUnmountFixture"), &BlockingReason));
			TEST_REQUIRE_TRUE(TEXT("Fixture itself mounts"), IPluginManager::Get().MountExplicitlyLoadedPlugin(TEXT("ModularTestUnmountFixture")));

			// The unmount-cycle tests assert the fixture starts unmounted, so this test restores that on every exit.
			ON_SCOPE_EXIT
			{
				FText UnmountFailReason;
				IPluginManager::Get().UnmountExplicitlyLoadedPlugin(TEXT("ModularTestUnmountFixture"), &UnmountFailReason, /*bAllowUnloadCode=*/false);
			};

			FString UnloadedModule;
			TEST_ASSERT_TRUE(TEXT("Mounted fixture reports all modules loaded"), UE::MTF::AreMountedModulesLoaded(TEXT("ModularTestUnmountFixture"), &UnloadedModule));
			TEST_ASSERT_TRUE(TEXT("No unloaded module named"), UnloadedModule.IsEmpty());

			TEST_ASSERT_FALSE(TEXT("An absent plugin never verifies"), UE::MTF::AreMountedModulesLoaded(TEXT("SelfTest_NoSuchPlugin"), &UnloadedModule));
		});
	});
}

void USelfTest_AssertIsValid::RunTest_Implementation(UModularTestSuite* Suite)
{
	USelfTest_AssertIsValid* ValidObj = NewObject<USelfTest_AssertIsValid>(GetTransientPackage());
	AssertIsValid(TEXT("Transient UObject is valid"), ValidObj);
}

void USelfTest_AsyncPhases::Setup_Implementation(UModularTestSuite* Suite)
{
	bSetupCallbackFired = true;
}

bool USelfTest_AsyncPhases::IsSetupComplete_Implementation()
{
	// Defer completion by a few ticks to exercise the actual async polling path.
	--TicksRemaining;
	return TicksRemaining <= 0;
}

void USelfTest_AsyncPhases::RunTest_Implementation(UModularTestSuite* Suite)
{
	AssertTrue(TEXT("Setup callback fired before RunTest"), bSetupCallbackFired);
	AssertTrue(TEXT("IsSetupComplete was true before RunTest"), TicksRemaining <= 0);
}

void USelfTest_AsyncRunTest::RunTest_Implementation(UModularTestSuite* Suite)
{
	bRunTestFired = true;
}

bool USelfTest_AsyncRunTest::IsTestComplete_Implementation()
{
	--TicksRemaining;
	return TicksRemaining <= 0;
}

void USelfTest_TeardownPhase::RunTest_Implementation(UModularTestSuite* Suite)
{
	AssertTrue(TEXT("RunTest executes before Teardown"), !bTeardownCalled);
}

void USelfTest_TeardownPhase::Teardown_Implementation(UModularTestSuite* Suite)
{
	bTeardownCalled = true;
}

bool USelfTest_TeardownPhase::IsTeardownComplete_Implementation()
{
	--TeardownTicks;
	return TeardownTicks <= 0;
}

void USelfTest_Discovery::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	TMap<FString, FModularTestConfig> AllConfigs = FModularTestDiscovery::FindAllTestConfigs();
	TEST_ASSERT_TRUE(TEXT("FindAllTestConfigs returns at least one entry"), AllConfigs.Num() > 0);

	const FString ParentPlugin = TEXT("ModularTestFramework");
	const FString ExpectedTestCompanion = TEXT("ModularTestFrameworkTests");

	const FModularTestConfig* Config = AllConfigs.Find(ParentPlugin);
	TEST_ASSERT_TRUE(TEXT("ModularTestFramework found in FindAllTestConfigs"), Config != nullptr);
	if (Config)
	{
		TEST_ASSERT_TRUE(TEXT("ModularTestFramework config has at least one entry"), Config->Entries.Num() > 0);
		if (Config->Entries.Num() > 0)
		{
			TEST_ASSERT_EQUAL_STRING(TEXT("First entry TestPlugin matches expected test companion"), Config->Entries[0].TestPlugin.ToString(), ExpectedTestCompanion);
		}
	}

	TOptional<FModularTestConfig> Targeted = FModularTestDiscovery::FindTestConfigFor(ParentPlugin);
	TEST_ASSERT_TRUE(TEXT("FindTestConfigFor returns a result"), Targeted.IsSet());
	if (Targeted.IsSet() && Targeted->Entries.Num() > 0)
	{
		TEST_ASSERT_EQUAL_STRING(TEXT("Targeted first-entry TestPlugin matches"), Targeted->Entries[0].TestPlugin.ToString(), ExpectedTestCompanion);
	}
#else
	AddError(TEXT("Discovery test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

#if WITH_MODULAR_TEST_RUNNER
void USelfTest_DiscoveryProviderJoin::FDeferredJoinProbeProvider::OnTestCompanionsMounted(const TArray<FString>& MountedTestCompanionNames, TFunction<void()> OnComplete)
{
	bWasInvoked = true;

	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[this, CapturedOwningTestWeak = OwningTestWeak, OnComplete = MoveTemp(OnComplete)](float DeltaSeconds) mutable
		{
			if (!CapturedOwningTestWeak.IsValid())
			{
				return false;
			}

			if (--RemainingTicksBeforeComplete > 0)
			{
				return true;
			}

			OnComplete();
			return false;
		}), 0.0f);
}

void USelfTest_DiscoveryProviderJoin::FImmediateJoinProbeProvider::OnTestCompanionsMounted(const TArray<FString>& MountedTestCompanionNames, TFunction<void()> OnComplete)
{
	bWasInvoked = true;
	OnComplete();
}
#endif

void USelfTest_DiscoveryProviderJoin::Setup_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	SlowProvider.OwningTestWeak = this;

	IModularFeatures::Get().RegisterModularFeature(IModularTestDiscoveryProvider::FeatureName, &SlowProvider);
	IModularFeatures::Get().RegisterModularFeature(IModularTestDiscoveryProvider::FeatureName, &FastProvider);

	// Fake companion name: any real registered provider (e.g. Verse's) sees no matching plugin and no-ops.
	TWeakObjectPtr<USelfTest_DiscoveryProviderJoin> WeakThis(this);

	FModularTestRunner::NotifyDiscoveryProvidersOfMountedCompanions({ TEXT("SelfTest_DiscoveryProviderJoinProbe") },
		[WeakThis]()
		{
			if (WeakThis.IsValid())
			{
				WeakThis->bDiscoveryCompleted = true;
			}
		});
#endif
}

bool USelfTest_DiscoveryProviderJoin::IsSetupComplete_Implementation()
{
#if WITH_MODULAR_TEST_RUNNER
	++SetupPollCount;
	return bDiscoveryCompleted;
#else
	return true;
#endif
}

void USelfTest_DiscoveryProviderJoin::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	TEST_ASSERT_TRUE(TEXT("Slow provider's OnTestCompanionsMounted was invoked"), SlowProvider.bWasInvoked);
	TEST_ASSERT_TRUE(TEXT("Fast provider's OnTestCompanionsMounted was invoked"), FastProvider.bWasInvoked);

	// FastProvider alone would resolve the join on the very first poll. Reaching completion
	// only after multiple polls proves the join waited for SlowProvider too, rather than
	// finalizing as soon as the fastest registered provider reported in.
	TEST_ASSERT_TRUE(TEXT("Join waited for the slower provider, not just the fastest"), SetupPollCount > 1);
#else
	AddError(TEXT("DiscoveryProviderJoin test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

void USelfTest_DiscoveryProviderJoin::BeginDestroy()
{
#if WITH_MODULAR_TEST_RUNNER
	// BeginDestroy runs unconditionally as part of normal UObject teardown, unlike
	// Teardown_Implementation which the framework skips on a cancelled/superseded run.
	IModularFeatures::Get().UnregisterModularFeature(IModularTestDiscoveryProvider::FeatureName, &SlowProvider);
	IModularFeatures::Get().UnregisterModularFeature(IModularTestDiscoveryProvider::FeatureName, &FastProvider);
#endif

	Super::BeginDestroy();
}

bool USelfTest_PythonDiscovery::ShouldSkip_Implementation(FString& OutReason) const
{
#if WITH_EDITOR
	if (!FModuleManager::Get().IsModuleLoaded(TEXT("PythonScriptPlugin")))
	{
		OutReason = TEXT("PythonScriptPlugin module not loaded");
		return true;
	}

	TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("ModularTestFrameworkTests"));
	if (!Plugin.IsValid())
	{
		OutReason = TEXT("ModularTestFrameworkTests plugin not found");
		return true;
	}

	const FString PythonTestFile = FPaths::Combine(Plugin->GetContentDir(), TEXT("Python"), TEXT("Tests"), TEXT("test_python_basic.py"));
	if (!FPaths::FileExists(PythonTestFile))
	{
		OutReason = TEXT("test_python_basic.py not present on disk");
		return true;
	}

	return false;
#else
	OutReason = TEXT("Python discovery requires WITH_EDITOR");
	return true;
#endif
}

void USelfTest_PythonDiscovery::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER && WITH_EDITOR
	// Walk every parent because discovery's parent-key can vary across re-registration passes.
	bool bFoundBasicPass = false;
	for (const TPair<FString, FModularTestRegistration>& Pair : FModularTestRegistry::Get().GetAllRegistrations())
	{
		for (const FRegisteredTestClass& RegisteredEntry : Pair.Value.TestClasses)
		{
			if (RegisteredEntry.TestClass.IsValid() && RegisteredEntry.TestClass->GetName() == TEXT("PySelfTest_BasicPass"))
			{
				bFoundBasicPass = true;
				break;
			}
		}

		if (bFoundBasicPass)
		{
			break;
		}
	}

	AssertTrue(TEXT("PySelfTest_BasicPass present in registry under some parent"), bFoundBasicPass);
#else
	AddError(TEXT("Python discovery test requires WITH_MODULAR_TEST_RUNNER && WITH_EDITOR"));
#endif
}

FString USelfTest_FingerprintNoPriorIsDirty::GetTags_Implementation() const
{
	return TEXT("[Smoke]");
}

void USelfTest_FingerprintNoPriorIsDirty::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	const FString SyntheticPath = TEXT("<selftest:FingerprintNoPriorIsDirty>");
	FModularTestRegistry::Get().ForgetPythonFile(SyntheticPath);

	FPythonFileFingerprint Probe;
	Probe.ModifiedTime = FDateTime(2026, 1, 1);
	Probe.Size = 100;
	Probe.ContentHash = 0xDEADBEEF;

	AssertTrue(TEXT("HasPythonFileChanged returns true when no prior record exists"), FModularTestRegistry::Get().HasPythonFileChanged(SyntheticPath, Probe));
#else
	AddError(TEXT("Fingerprint test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

FString USelfTest_FingerprintMatchIsClean::GetTags_Implementation() const
{
	return TEXT("[Smoke]");
}

void USelfTest_FingerprintMatchIsClean::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	const FString SyntheticPath = TEXT("<selftest:FingerprintMatchIsClean>");

	FPythonFileFingerprint Recorded;
	Recorded.ModifiedTime = FDateTime(2026, 6, 8, 12, 0, 0);
	Recorded.Size = 4096;
	Recorded.ContentHash = 0xCAFEF00D;

	FModularTestRegistry::Get().RecordPythonFile(SyntheticPath, Recorded);
	AssertFalse(TEXT("HasPythonFileChanged returns false when fingerprint matches the recorded value"), FModularTestRegistry::Get().HasPythonFileChanged(SyntheticPath, Recorded));

	FModularTestRegistry::Get().ForgetPythonFile(SyntheticPath);
#else
	AddError(TEXT("Fingerprint test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

FString USelfTest_FingerprintHashDifferentIsDirty::GetTags_Implementation() const
{
	return TEXT("[Smoke]");
}

void USelfTest_FingerprintHashDifferentIsDirty::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	const FString SyntheticPath = TEXT("<selftest:FingerprintHashDifferentIsDirty>");

	FPythonFileFingerprint Recorded;
	Recorded.ModifiedTime = FDateTime(2026, 6, 8, 12, 0, 0);
	Recorded.Size = 4096;
	Recorded.ContentHash = 0x1111111111111111ULL;

	FModularTestRegistry::Get().RecordPythonFile(SyntheticPath, Recorded);

	FPythonFileFingerprint ContentChanged = Recorded;
	ContentChanged.ContentHash = 0x2222222222222222ULL;

	AssertTrue(TEXT("HasPythonFileChanged returns true when content hash differs but mtime+size match"), FModularTestRegistry::Get().HasPythonFileChanged(SyntheticPath, ContentChanged));

	FModularTestRegistry::Get().ForgetPythonFile(SyntheticPath);
#else
	AddError(TEXT("Fingerprint test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

FString USelfTest_FingerprintForgetRemoves::GetTags_Implementation() const
{
	return TEXT("[Smoke]");
}

void USelfTest_FingerprintForgetRemoves::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	const FString SyntheticPath = TEXT("<selftest:FingerprintForgetRemoves>");

	FPythonFileFingerprint Recorded;
	Recorded.ModifiedTime = FDateTime(2026, 6, 8, 12, 0, 0);
	Recorded.Size = 4096;
	Recorded.ContentHash = 0xABCDEF0123456789ULL;

	FModularTestRegistry::Get().RecordPythonFile(SyntheticPath, Recorded);
	FModularTestRegistry::Get().ForgetPythonFile(SyntheticPath);

	AssertTrue(TEXT("HasPythonFileChanged returns true after ForgetPythonFile removes the entry"), FModularTestRegistry::Get().HasPythonFileChanged(SyntheticPath, Recorded));

	TArray<FString> Tracked;
	FModularTestRegistry::Get().GetTrackedPythonFiles(Tracked);
	AssertFalse(TEXT("GetTrackedPythonFiles no longer reports the forgotten path"), Tracked.Contains(SyntheticPath));
#else
	AddError(TEXT("Fingerprint test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

TSubclassOf<UModularTestSuite> USelfTest_NoMap::GetTestSuite_Implementation() const
{
	return UTransientWorldTestSuite::StaticClass();
}

void USelfTest_NoMap::RunTest_Implementation(UModularTestSuite* Suite)
{
	UWorld* World = Suite->GetTestWorld();
	AssertIsValid(TEXT("World provided by transient suite"), World);
}

bool USelfTest_AlwaysSkipped::ShouldSkip_Implementation(FString& OutReason) const
{
	OutReason = TEXT("This test always skips to verify ShouldSkip works");
	return true;
}

void USelfTest_AlwaysSkipped::RunTest_Implementation(UModularTestSuite* Suite)
{
	AddError(TEXT("RunTest was called on a test that should have been skipped!"));
}

void USelfTest_AlwaysXfail::RunTest_Implementation(UModularTestSuite* Suite)
{
	MarkExpectedFailure(TEXT("Intentional xfail to verify [XFAIL] display"));
	AddError(TEXT("This failure is expected"));
}

void USelfTest_FailureRecording::RunTest_Implementation(UModularTestSuite* Suite)
{
	{
		UModularTest* Inner = NewObject<USelfTest_FailureRecording>(GetTransientPackage());
		Inner->AddError(TEXT("intentional test error"));
		AssertTrue(TEXT("AddError causes HasErrors"), Inner->HasErrors());
		AssertEqual_Int(TEXT("One error recorded"), Inner->GetExecutionInfo().GetErrorTotal(), 1);
		AssertEqual_Int(TEXT("One entry total"), Inner->GetExecutionInfo().GetEntries().Num(), 1);
		AssertTrue(TEXT("Error contains message"), Inner->GetExecutionInfo().GetEntries()[0].Event.Message.Contains(TEXT("intentional test error")));
	}

	{
		UModularTest* Inner = NewObject<USelfTest_FailureRecording>(GetTransientPackage());
		Inner->AddWarning(TEXT("test warning"));
		AssertFalse(TEXT("Warning does not cause HasErrors"), Inner->HasErrors());
		AssertEqual_Int(TEXT("One warning recorded"), Inner->GetExecutionInfo().GetWarningTotal(), 1);
	}

	{
		UModularTest* Inner = NewObject<USelfTest_FailureRecording>(GetTransientPackage());
		Inner->AddMessage(TEXT("test info"));
		AssertFalse(TEXT("Info does not cause HasErrors"), Inner->HasErrors());
		AssertEqual_Int(TEXT("One entry recorded"), Inner->GetExecutionInfo().GetEntries().Num(), 1);
	}

	{
		UModularTest* Inner = NewObject<USelfTest_FailureRecording>(GetTransientPackage());
		Inner->AddError(TEXT("error 1"));
		Inner->AddError(TEXT("error 2"));
		Inner->AddError(TEXT("error 3"));
		AssertEqual_Int(TEXT("Three errors accumulated"), Inner->GetExecutionInfo().GetErrorTotal(), 3);
	}

	{
		UModularTest* Inner = NewObject<USelfTest_FailureRecording>(GetTransientPackage());
		Inner->AddError(TEXT("first line\nsecond line\r\nthird\tline"));
		const FString& RecordedMessage = Inner->GetExecutionInfo().GetEntries()[0].Event.Message;
		AssertFalse(TEXT("AddError strips embedded newlines"), RecordedMessage.Contains(TEXT("\n")));
		AssertFalse(TEXT("AddError strips embedded carriage returns"), RecordedMessage.Contains(TEXT("\r")));
		AssertFalse(TEXT("AddError strips embedded tabs"), RecordedMessage.Contains(TEXT("\t")));
		AssertTrue(TEXT("AddError keeps every line's content"),
			RecordedMessage.Contains(TEXT("first line")) && RecordedMessage.Contains(TEXT("second line")) && RecordedMessage.Contains(TEXT("third")) && RecordedMessage.Contains(TEXT("line")));
	}

	{
		UModularTest* Inner = NewObject<USelfTest_FailureRecording>(GetTransientPackage());
		Inner->AddWarning(TEXT("first line\nsecond line"));
		const FString& RecordedMessage = Inner->GetExecutionInfo().GetEntries()[0].Event.Message;
		AssertFalse(TEXT("AddWarning strips embedded newlines"), RecordedMessage.Contains(TEXT("\n")));
	}

	{
		UModularTest* Inner = NewObject<USelfTest_FailureRecording>(GetTransientPackage());
		Inner->AddCapturedRecord(TEXT("match text"), TEXT("first line\nsecond line"), /*bAsError=*/ true);
		const FString& RecordedMessage = Inner->GetExecutionInfo().GetEntries()[0].Event.Message;
		AssertFalse(TEXT("AddCapturedRecord strips embedded newlines"), RecordedMessage.Contains(TEXT("\n")));
	}

	{
		UModularTest* Inner = NewObject<USelfTest_FailureRecording>(GetTransientPackage());
		Inner->AddMessage(TEXT("first line\nsecond line"));
		const FString& RecordedMessage = Inner->GetExecutionInfo().GetEntries()[0].Event.Message;
		AssertFalse(TEXT("AddMessage strips embedded newlines"), RecordedMessage.Contains(TEXT("\n")));
	}

	{
		UModularTest* Inner = NewObject<USelfTest_FailureRecording>(GetTransientPackage());
		AssertFalse(TEXT("Fresh instance has no errors"), Inner->HasErrors());
		AssertEqual_Int(TEXT("Fresh error count is 0"), Inner->GetExecutionInfo().GetErrorTotal(), 0);
		AssertEqual_Int(TEXT("Fresh warning count is 0"), Inner->GetExecutionInfo().GetWarningTotal(), 0);
		AssertEqual_Int(TEXT("Fresh entry count is 0"), Inner->GetExecutionInfo().GetEntries().Num(), 0);
	}
}

void USelfTest_AssertionFailures::RunTest_Implementation(UModularTestSuite* Suite)
{
	auto ExpectFail = [this](const FString& Label, TFunction<void(UModularTest*)> Action)
	{
		UModularTest* Inner = NewObject<USelfTest_AssertionFailures>(GetTransientPackage());
		Action(Inner);
		AssertTrue(FString::Printf(TEXT("%s: should fail"), *Label), Inner->HasErrors());
	};

	auto ExpectPass = [this](const FString& Label, TFunction<void(UModularTest*)> Action)
	{
		UModularTest* Inner = NewObject<USelfTest_AssertionFailures>(GetTransientPackage());
		Action(Inner);
		AssertFalse(FString::Printf(TEXT("%s: should pass"), *Label), Inner->HasErrors());
	};

	ExpectFail(TEXT("AssertTrue(false) should record error"),
		[](UModularTest* T) { T->AssertTrue(TEXT("condition must be true"), false); });
	ExpectFail(TEXT("AssertFalse(true) should record error"),
		[](UModularTest* T) { T->AssertFalse(TEXT("condition must be false"), true); });
	ExpectFail(TEXT("AssertIsValid(null) should record error"),
		[](UModularTest* T) { T->AssertIsValid(TEXT("object must be valid"), nullptr); });
	ExpectFail(TEXT("AssertEqual_Int mismatch should record error"),
		[](UModularTest* T) { T->AssertEqual_Int(TEXT("values must match"), 1, 2); });
	ExpectFail(TEXT("AssertEqual_Float mismatch should record error"),
		[](UModularTest* T) { T->AssertEqual_Float(TEXT("floats must match"), 1.0f, 2.0f); });
	ExpectFail(TEXT("AssertEqual_Name mismatch should record error"),
		[](UModularTest* T) { T->AssertEqual_Name(TEXT("names must match"), FName(TEXT("Foo")), FName(TEXT("Bar"))); });
	ExpectFail(TEXT("AssertEqual_String mismatch should record error"),
		[](UModularTest* T) { T->AssertEqual_String(TEXT("strings must match"), TEXT("a"), TEXT("b")); });
	ExpectFail(TEXT("AssertTrue(A != B) same should record error"),
		[](UModularTest* T) { T->AssertTrue(TEXT("values must differ"), 7 != 7); });
	ExpectFail(TEXT("AssertTrue(A != B) strings same should record error"),
		[](UModularTest* T) { T->AssertTrue(TEXT("strings must differ"), FString(TEXT("same")) != FString(TEXT("same"))); }); //-V501
	ExpectFail(TEXT("AssertNull with non-null should record error"),
		[](UModularTest* T) { T->AssertNull(TEXT("pointer must be null"), T); });
	ExpectFail(TEXT("AssertTrue(Contains) needle missing should record error"),
		[](UModularTest* T) { T->AssertTrue(TEXT("haystack must contain needle"), FString(TEXT("hello")).Contains(TEXT("missing"))); });

	ExpectPass(TEXT("AssertTrue(true) should pass"),
		[](UModularTest* T) { T->AssertTrue(TEXT("condition is true"), true); });
	ExpectPass(TEXT("AssertFalse(false) should pass"),
		[](UModularTest* T) { T->AssertFalse(TEXT("condition is false"), false); });
	ExpectPass(TEXT("AssertEqual_Int matching should pass"),
		[](UModularTest* T) { T->AssertEqual_Int(TEXT("values match"), 5, 5); });
	ExpectPass(TEXT("AssertEqual_Float within tolerance should pass"),
		[](UModularTest* T) { T->AssertEqual_Float(TEXT("floats are near"), 1.0f, 1.00001f); });
	ExpectPass(TEXT("AssertEqual_Name matching should pass"),
		[](UModularTest* T) { T->AssertEqual_Name(TEXT("names match"), FName(TEXT("A")), FName(TEXT("A"))); });
	ExpectPass(TEXT("AssertEqual_String matching should pass"),
		[](UModularTest* T) { T->AssertEqual_String(TEXT("strings match"), TEXT("hello"), TEXT("hello")); });
	ExpectPass(TEXT("AssertTrue(A != B) different should pass"),
		[](UModularTest* T) { T->AssertTrue(TEXT("values differ"), 1 != 2); });
	ExpectPass(TEXT("AssertTrue(A != B) strings different should pass"),
		[](UModularTest* T) { T->AssertTrue(TEXT("strings differ"), FString(TEXT("a")) != FString(TEXT("b"))); });
	ExpectPass(TEXT("AssertNull with nullptr should pass"),
		[](UModularTest* T) { T->AssertNull(TEXT("pointer is null"), nullptr); });
	ExpectPass(TEXT("AssertTrue(Contains) needle found should pass"),
		[](UModularTest* T) { T->AssertTrue(TEXT("haystack contains needle"), FString(TEXT("hello world")).Contains(TEXT("world"))); });
}

void USelfTest_FatalAssertions::RunTest_Implementation(UModularTestSuite* Suite)
{
	auto TestFatal = [this](const FString& Label, TFunction<void(UModularTest*)> Action, bool bShouldBeFatal)
	{
		UModularTest* Inner = NewObject<USelfTest_FatalAssertions>(GetTransientPackage());
		Action(Inner);

		if (bShouldBeFatal)
		{
			AssertTrue(FString::Printf(TEXT("%s: should have errors"), *Label), Inner->HasErrors());
			AssertTrue(FString::Printf(TEXT("%s: should set fatal flag"), *Label), Inner->HasFatalFailure());
		}
		else
		{
			AssertFalse(FString::Printf(TEXT("%s: should have no errors"), *Label), Inner->HasErrors());
			AssertFalse(FString::Printf(TEXT("%s: no fatal flag"), *Label), Inner->HasFatalFailure());
		}
	};

	{
		UModularTest* Inner = NewObject<USelfTest_FatalAssertions>(GetTransientPackage());
		AssertFalse(TEXT("Fresh instance no fatal"), Inner->HasFatalFailure());
	}

	TestFatal(TEXT("RequireTrue(false) should fail fatally"),
		[](UModularTest* T) { T->RequireTrue(TEXT("condition must be true"), false); }, true);
	TestFatal(TEXT("RequireFalse(true) should fail fatally"),
		[](UModularTest* T) { T->RequireFalse(TEXT("condition must be false"), true); }, true);
	TestFatal(TEXT("RequireIsValid(null) should fail fatally"),
		[](UModularTest* T) { T->RequireIsValid(TEXT("object must be valid"), nullptr); }, true);
	TestFatal(TEXT("RequireEqual_Int mismatch should fail fatally"),
		[](UModularTest* T) { T->RequireEqual_Int(TEXT("values must match"), 1, 2); }, true);
	TestFatal(TEXT("RequireEqual_String mismatch should fail fatally"),
		[](UModularTest* T) { T->RequireEqual_String(TEXT("strings must match"), TEXT("a"), TEXT("b")); }, true);

	TestFatal(TEXT("RequireTrue(true) should pass"),
		[](UModularTest* T) { T->RequireTrue(TEXT("condition is true"), true); }, false);
	TestFatal(TEXT("RequireFalse(false) should pass"),
		[](UModularTest* T) { T->RequireFalse(TEXT("condition is false"), false); }, false);
	TestFatal(TEXT("RequireEqual_Int matching should pass"),
		[](UModularTest* T) { T->RequireEqual_Int(TEXT("values match"), 5, 5); }, false);
	TestFatal(TEXT("RequireEqual_String matching should pass"),
		[](UModularTest* T) { T->RequireEqual_String(TEXT("strings match"), TEXT("hi"), TEXT("hi")); }, false);
}

void USelfTest_SkipAndXfail::RunTest_Implementation(UModularTestSuite* Suite)
{
	{
		UModularTest* Inner = NewObject<USelfTest_SkipAndXfail>(GetTransientPackage());
		FString Reason;
		AssertFalse(TEXT("Default ShouldSkip returns false"), Inner->ShouldSkip(Reason));
	}

	{
		UModularTest* Inner = NewObject<USelfTest_SkipAndXfail>(GetTransientPackage());
		AssertFalse(TEXT("Fresh instance not xfail"), Inner->IsExpectedFailure());

		Inner->MarkExpectedFailure(TEXT("known bug in dependency"));
		AssertTrue(TEXT("MarkExpectedFailure sets flag"), Inner->IsExpectedFailure());
		AssertEqual_String(TEXT("Xfail reason recorded"), Inner->GetExpectedFailureReason(), TEXT("known bug in dependency"));
	}

	{
		UModularTest* Inner = NewObject<USelfTest_SkipAndXfail>(GetTransientPackage());
		Inner->MarkExpectedFailure(TEXT("reason"));
		AssertFalse(TEXT("Xfail instance has no errors before failure"), Inner->HasErrors());
	}

	{
		UModularTest* Inner = NewObject<USelfTest_SkipAndXfail>(GetTransientPackage());
		AssertFalse(TEXT("Fresh instance has no skip request"), Inner->IsSkipRequested());
		AssertTrue(TEXT("Fresh instance has no skip reason"), Inner->GetSkipReason().IsEmpty());

		Inner->MarkSkipped(TEXT("backend cannot host this op"));
		AssertTrue(TEXT("MarkSkipped sets flag"), Inner->IsSkipRequested());
		AssertEqual_String(TEXT("Skip reason recorded"), Inner->GetSkipReason(), TEXT("backend cannot host this op"));
		AssertFalse(TEXT("MarkSkipped records no errors"), Inner->HasErrors());
	}

	{
		UModularTest* Inner = NewObject<USelfTest_SkipAndXfail>(GetTransientPackage());
		Inner->MarkSkipped(TEXT("reason"));
		Inner->ClearDiagnostics();

		AssertFalse(TEXT("ClearDiagnostics drops the skip request"), Inner->IsSkipRequested());
		AssertTrue(TEXT("ClearDiagnostics drops the skip reason"), Inner->GetSkipReason().IsEmpty());
	}

	{
		UModularTest* Inner = NewObject<USelfTest_SkipAndXfail>(GetTransientPackage());
		Inner->AddError(TEXT("intentional error recorded before the skip request"));
		Inner->MarkSkipped(TEXT("skip requested after an error"));

		AssertTrue(TEXT("MarkSkipped does not drop a recorded error"), Inner->HasErrors());
		AssertTrue(TEXT("MarkSkipped still records the request alongside the error"), Inner->IsSkipRequested());
	}
}

void USelfTest_DiagnosticMessages::RunTest_Implementation(UModularTestSuite* Suite)
{
	// Verify that assertion failures produce error messages containing the
	// "what" description passed by the caller. We don't check exact format
	// or exact value rendering - just that the description is preserved.
	auto CheckDiagnostic = [this](const FString& Label, TFunction<void(UModularTest*)> Action, const FString& ExpectedSubstring)
	{
		UModularTest* Inner = NewObject<USelfTest_DiagnosticMessages>(GetTransientPackage());
		Action(Inner);
		AssertTrue(FString::Printf(TEXT("%ls: error recorded"), *Label), Inner->HasErrors());
		if (Inner->HasErrors())
		{
			AssertTrue(FString::Printf(TEXT("%ls: error contains description"), *Label),
				Inner->GetExecutionInfo().GetEntries()[0].Event.Message.Contains(ExpectedSubstring));
		}
	};

	CheckDiagnostic(TEXT("Int equality"),
		[](UModularTest* T) { T->AssertEqual_Int(TEXT("value check"), 42, 99); },
		TEXT("value check"));

	CheckDiagnostic(TEXT("String equality"),
		[](UModularTest* T) { T->AssertEqual_String(TEXT("string check"), TEXT("got_this"), TEXT("wanted_that")); },
		TEXT("string check"));

	CheckDiagnostic(TEXT("Float equality"),
		[](UModularTest* T) { T->AssertEqual_Float(TEXT("float check"), 3.14f, 2.71f); },
		TEXT("float check"));

	CheckDiagnostic(TEXT("Name equality"),
		[](UModularTest* T) { T->AssertEqual_Name(TEXT("name check"), FName(TEXT("Alpha")), FName(TEXT("Beta"))); },
		TEXT("name check"));

	CheckDiagnostic(TEXT("Fatal require"),
		[](UModularTest* T) { T->RequireTrue(TEXT("precondition"), false); },
		TEXT("precondition"));
}

void USelfTest_ComparisonAssertions::RunTest_Implementation(UModularTestSuite* Suite)
{
	AssertGreaterThan_Int(TEXT("10 > 5"), 10, 5);
	AssertLessThan_Int(TEXT("3 < 7"), 3, 7);
	AssertGreaterThan_Float(TEXT("1.5 > 1.0"), 1.5f, 1.0f);
	AssertLessThan_Float(TEXT("0.1 < 0.5"), 0.1f, 0.5f);

	// Negative paths
	auto ExpectFail = [this](const FString& Label, TFunction<void(UModularTest*)> Action)
	{
		UModularTest* Inner = NewObject<USelfTest_ComparisonAssertions>(GetTransientPackage());
		Action(Inner);
		AssertTrue(FString::Printf(TEXT("%ls should fail"), *Label), Inner->HasErrors());
	};

	ExpectFail(TEXT("GreaterThan_Int 3>5 should fail"),
		[](UModularTest* T) { T->AssertGreaterThan_Int(TEXT("3 must be greater than 5"), 3, 5); });
	ExpectFail(TEXT("GreaterThan_Int 5>5 should fail (not strictly greater)"),
		[](UModularTest* T) { T->AssertGreaterThan_Int(TEXT("5 must be greater than 5"), 5, 5); });
	ExpectFail(TEXT("LessThan_Int 7<3 should fail"),
		[](UModularTest* T) { T->AssertLessThan_Int(TEXT("7 must be less than 3"), 7, 3); });
	ExpectFail(TEXT("LessThan_Int 3<3 should fail (not strictly less)"),
		[](UModularTest* T) { T->AssertLessThan_Int(TEXT("3 must be less than 3"), 3, 3); });
	ExpectFail(TEXT("GreaterThan_Float 1.0>1.5 should fail"),
		[](UModularTest* T) { T->AssertGreaterThan_Float(TEXT("1.0 must be greater than 1.5"), 1.0f, 1.5f); });
	ExpectFail(TEXT("LessThan_Float 0.5<0.1 should fail"),
		[](UModularTest* T) { T->AssertLessThan_Float(TEXT("0.5 must be less than 0.1"), 0.5f, 0.1f); });
}

void USelfTest_LatentPhaseOrder::Setup_Implementation(UModularTestSuite* Suite)
{
	PhaseLog.Add(TEXT("Setup"));
}

void USelfTest_LatentPhaseOrder::RunTest_Implementation(UModularTestSuite* Suite)
{
	PhaseLog.Add(TEXT("RunTest"));

	AssertEqual_Int(TEXT("Exactly 2 phases logged so far"), PhaseLog.Num(), 2);
	if (PhaseLog.Num() >= 1)
	{
		AssertEqual_String(TEXT("Phase 0 is Setup"), PhaseLog[0], TEXT("Setup"));
	}
	if (PhaseLog.Num() >= 2)
	{
		AssertEqual_String(TEXT("Phase 1 is RunTest"), PhaseLog[1], TEXT("RunTest"));
	}
}

void USelfTest_LatentPhaseOrder::Teardown_Implementation(UModularTestSuite* Suite)
{
	PhaseLog.Add(TEXT("Teardown"));
	// Teardown runs after RunTest but before result collection.
	// Assertions here would be recorded but not affect the already-logged result.
}

void USelfTest_FatalSkipsRunTest::Setup_Implementation(UModularTestSuite* Suite)
{
	MarkExpectedFailure(TEXT("Intentional fatal to verify RunTest is skipped"));
	RequireTrue(TEXT("Intentional fatal to test short-circuit"), false);
}

void USelfTest_FatalSkipsRunTest::RunTest_Implementation(UModularTestSuite* Suite)
{
	// If the latent pipeline is correct, this never executes because
	// Setup had a fatal failure. If this DOES run, we add a second
	// error with a distinct message so the test output makes the
	// regression obvious (two errors instead of one).
	bRunTestCalled = true;
	AddError(TEXT("REGRESSION: RunTest was called despite fatal failure in Setup"));
}

void USelfTest_ExtendedRequire::RunTest_Implementation(UModularTestSuite* Suite)
{
	auto TestFatal = [this](const FString& Label, TFunction<void(UModularTest*)> Action, bool bExpectFatal)
	{
		UModularTest* Inner = NewObject<USelfTest_ExtendedRequire>(GetTransientPackage());
		Action(Inner);
		AssertEqual_Int(FString::Printf(TEXT("%ls fatal=%d"), *Label, bExpectFatal ? 1 : 0),
			Inner->HasFatalFailure() ? 1 : 0, bExpectFatal ? 1 : 0);
	};

	TestFatal(TEXT("RequireEqual_Float matching should pass"),
		[](UModularTest* T) { T->RequireEqual_Float(TEXT("floats match"), 1.0f, 1.0f); }, false);
	TestFatal(TEXT("RequireEqual_Float mismatch should fail fatally"),
		[](UModularTest* T) { T->RequireEqual_Float(TEXT("floats must match"), 1.0f, 2.0f); }, true);

	TestFatal(TEXT("RequireNull with nullptr should pass"),
		[](UModularTest* T) { T->RequireNull(TEXT("pointer is null"), nullptr); }, false);
	TestFatal(TEXT("RequireNull with valid object should fail fatally"),
		[](UModularTest* T) { T->RequireNull(TEXT("pointer must be null"), GetTransientPackage()); }, true);

	TestFatal(TEXT("RequireTrue(A != B) with different values should pass"),
		[](UModularTest* T) { T->RequireTrue(TEXT("values differ"), 1 != 2); }, false);
	TestFatal(TEXT("RequireTrue(A != B) with same values should fail fatally"),
		[](UModularTest* T) { T->RequireTrue(TEXT("values must differ"), 5 != 5); }, true);

	TestFatal(TEXT("RequireTrue(A != B) strings different should pass"),
		[](UModularTest* T) { T->RequireTrue(TEXT("strings differ"), FString(TEXT("a")) != FString(TEXT("b"))); }, false);
	TestFatal(TEXT("RequireTrue(A != B) strings same should fail fatally"),
		[](UModularTest* T) { T->RequireTrue(TEXT("strings must differ"), FString(TEXT("a")) != FString(TEXT("a"))); }, true); //-V501

	TestFatal(TEXT("RequireTrue(Contains) with needle present should pass"),
		[](UModularTest* T) { T->RequireTrue(TEXT("haystack contains needle"), FString(TEXT("hello world")).Contains(TEXT("world"))); }, false);
	TestFatal(TEXT("RequireTrue(Contains) with needle missing should fail fatally"),
		[](UModularTest* T) { T->RequireTrue(TEXT("haystack must contain needle"), FString(TEXT("hello")).Contains(TEXT("xyz"))); }, true);
}

void USelfTest_ControlFlowAsync::RunTest_Implementation(UModularTestSuite* Suite)
{
	Flow = MakeShared<FControlFlow>(TEXT("SelfTest_ControlFlowAsync"));

	Flow->QueueStep(this, &USelfTest_ControlFlowAsync::StepOne);
	Flow->QueueStep(this, &USelfTest_ControlFlowAsync::StepTwoAsync);
	Flow->QueueStep(this, &USelfTest_ControlFlowAsync::StepThree);

	Flow->OnFlowComplete().AddWeakLambda(this, [this]()
	{
		AssertEqual_Int(TEXT("All 3 steps executed"), StepLog.Num(), 3);
		if (StepLog.Num() >= 3)
		{
			AssertEqual_String(TEXT("Step 0"), StepLog[0], TEXT("StepOne"));
			AssertEqual_String(TEXT("Step 1"), StepLog[1], TEXT("StepTwoAsync"));
			AssertEqual_String(TEXT("Step 2"), StepLog[2], TEXT("StepThree"));
		}
	});

	Flow->ExecuteFlow();
}

bool USelfTest_ControlFlowAsync::IsTestComplete_Implementation()
{
	return Flow.IsValid() && !Flow->IsRunning();
}

void USelfTest_ControlFlowAsync::StepOne()
{
	StepLog.Add(TEXT("StepOne"));
}

void USelfTest_ControlFlowAsync::StepTwoAsync(TSharedRef<FControlFlowNode> FlowHandle)
{
	// Simulate async work - the FControlFlowNodeRef signature makes this a
	// QueueWait step. The flow pauses until ContinueFlow() is called.
	// In a real test you'd bind a delegate callback here (e.g. asset load
	// complete, GameFeature state transition). For this self-test we just continue
	// immediately to verify the wiring works.
	StepLog.Add(TEXT("StepTwoAsync"));
	FlowHandle->ContinueFlow();
}

void USelfTest_ControlFlowAsync::StepThree()
{
	StepLog.Add(TEXT("StepThree"));
}

void USelfTest_AsyncDelegateSetup::Setup_Implementation(UModularTestSuite* Suite)
{
	// Schedule a ticker that completes after 2 ticks, simulating real async
	// work (asset load, network request, etc). The runner polls
	// IsSetupComplete each tick until this fires.
	FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateWeakLambda(this, [this](float DeltaTime) -> bool
		{
			++TickCount;
			if (TickCount >= 2)
			{
				bAsyncWorkDone = true;
				return false;
			}
			return true;
		}));
}

bool USelfTest_AsyncDelegateSetup::IsSetupComplete_Implementation()
{
	return bAsyncWorkDone;
}

void USelfTest_AsyncDelegateSetup::RunTest_Implementation(UModularTestSuite* Suite)
{
	AssertTrue(TEXT("Async setup completed before RunTest"), bAsyncWorkDone);
	AssertGreaterThan_Int(TEXT("Ticker fired at least 2 times"), TickCount, 1);
}

bool USelfTest_ConditionalSkip::ShouldSkip_Implementation(FString& OutReason) const
{
	// Skip when AutomationWorker module is not loaded. Real tests would
	// check for a subsystem, feature flag, or platform capability here.
	if (!FModuleManager::Get().IsModuleLoaded(TEXT("AutomationWorker")))
	{
		OutReason = TEXT("AutomationWorker module not loaded");
		return true;
	}
	return false;
}

void USelfTest_ConditionalSkip::RunTest_Implementation(UModularTestSuite* Suite)
{
	AssertTrue(TEXT("AutomationWorker is loaded"), FModuleManager::Get().IsModuleLoaded(TEXT("AutomationWorker")));
}

void USelfTest_TeardownCleanup::Setup_Implementation(UModularTestSuite* Suite)
{
	UTeardownTestObject* TestObj = NewObject<UTeardownTestObject>(GetTransientPackage(), NAME_None, RF_MarkAsRootSet);
	WeakRef = TestObj;
}

void USelfTest_TeardownCleanup::RunTest_Implementation(UModularTestSuite* Suite)
{
	AssertTrue(TEXT("Object created in Setup still alive"), WeakRef.IsValid());
}

void USelfTest_TeardownCleanup::Teardown_Implementation(UModularTestSuite* Suite)
{
	if (UObject* Obj = WeakRef.Get())
	{
		Obj->RemoveFromRoot();
	}
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
}

TArray<FName> USelfTest_Parameterized::GetParameterNames_Implementation() const
{
	return { FName(TEXT("Alpha")), FName(TEXT("Beta")), FName(TEXT("Gamma")) };
}

void USelfTest_Parameterized::RunTest_Implementation(UModularTestSuite* Suite)
{
	FName Param = GetParameterName();
	TEST_ASSERT_FALSE(TEXT("Parameter name is set"), Param.IsNone());
	TEST_ASSERT_TRUE(TEXT("Parameter is one of the expected values"),
		Param == TEXT("Alpha") || Param == TEXT("Beta") || Param == TEXT("Gamma"));
}

UWorld* UCustomMapTestSuite::GetLoadedWorld() const
{
	return LoadedWorld;
}

void UCustomMapTestSuite::SetupTestSuite_Implementation()
{
	const FString MapPath = TEXT("/Engine/Maps/Templates/Template_Default");
	UPackage* MapPackage = LoadPackage(nullptr, *MapPath, LOAD_None);
	if (!MapPackage)
	{
		SetShouldSkipTests(true, FString::Printf(TEXT("Map package '%ls' not available"), *MapPath));
		return;
	}

	LoadedWorld = UWorld::FindWorldInPackage(MapPackage);
	if (!LoadedWorld)
	{
		SetShouldSkipTests(true, FString::Printf(TEXT("No world found in package '%ls'"), *MapPath));
		return;
	}

	// Template_Default is shared and may already be initialized; re-initializing trips an ensure and teardown would destroy a world this suite does not own.
	bOwnsWorld = !LoadedWorld->IsInitialized();

	PreviousWorldType = LoadedWorld->WorldType;
	LoadedWorld->WorldType = EWorldType::Game;

	if (!bOwnsWorld)
	{
		return;
	}

	LoadedWorld->InitWorld();
	LoadedWorld->AddToRoot();

	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(LoadedWorld);
	LoadedWorld->InitializeActorsForPlay(FURL());
	LoadedWorld->BeginPlay();
}

void UCustomMapTestSuite::TeardownTestSuite_Implementation()
{
	if (!LoadedWorld)
	{
		return;
	}

	if (bOwnsWorld)
	{
		GEngine->DestroyWorldContext(LoadedWorld);
		LoadedWorld->DestroyWorld(false);
		LoadedWorld->RemoveFromRoot();
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	}
	else
	{
		// Restore the borrowed editor world's type; left as Game it trips the stale-world ensure on every later LoadMap.
		LoadedWorld->WorldType = PreviousWorldType;
	}

	LoadedWorld = nullptr;
}

bool USelfTest_CustomMap::ShouldSkip_Implementation(FString& OutReason) const
{
	FString FilePath;
	if (!FPackageName::TryConvertLongPackageNameToFilename(TEXT("/Engine/Maps/Templates/Template_Default"), FilePath, FPackageName::GetMapPackageExtension()))
	{
		OutReason = TEXT("Template_Default map not found on disk");
		return true;
	}
	if (!FPaths::FileExists(FilePath))
	{
		OutReason = TEXT("Template_Default map not synced");
		return true;
	}
	return false;
}

TSubclassOf<UModularTestSuite> USelfTest_CustomMap::GetTestSuite_Implementation() const
{
	return UCustomMapTestSuite::StaticClass();
}

void USelfTest_CustomMap::RunTest_Implementation(UModularTestSuite* Suite)
{
	UCustomMapTestSuite* MapSuite = CastChecked<UCustomMapTestSuite>(Suite);
	UWorld* World = MapSuite->GetLoadedWorld();
	AssertIsValid(TEXT("World provided for custom map"), World);
	if (!World)
	{
		return;
	}

	AssertTrue(TEXT("World is a game world"),
		World->WorldType == EWorldType::Game);

	AssertTrue(TEXT("World package name contains Template_Default"),
		World->GetOutermost()->GetName().Contains(TEXT("Template_Default")));
}

void UHookTrackingSuite::OnBeforeTest(UModularTest* Test)
{
	Super::OnBeforeTest(Test);
	++BeforeTestCount;
	LastBeforeTest = Test;
}

void UHookTrackingSuite::OnAfterTest(UModularTest* Test)
{
	Super::OnAfterTest(Test);
	++AfterTestCount;
	LastAfterTest = Test;
}

void UHookTrackingSuite::TeardownTestSuite_Implementation()
{
	if (BeforeTestCount != AfterTestCount)
	{
		AddError(FString::Printf(TEXT("Hook count mismatch: %d OnBeforeTest, %d OnAfterTest"),
			BeforeTestCount, AfterTestCount));
	}
}

TSubclassOf<UModularTestSuite> USelfTest_OnBeforeAfterTest::GetTestSuite_Implementation() const
{
	return UHookTrackingSuite::StaticClass();
}

void USelfTest_OnBeforeAfterTest::RunTest_Implementation(UModularTestSuite* Suite)
{
	UHookTrackingSuite* HookSuite = CastChecked<UHookTrackingSuite>(Suite);
	AssertTrue(TEXT("OnBeforeTest fired for this dispatch"), HookSuite->BeforeTestCount >= 1);
	AssertTrue(TEXT("OnBeforeTest received correct test pointer"), HookSuite->LastBeforeTest.Get() == this);
}

DEFINE_LOG_CATEGORY_STATIC(LogErrorCaptureTest, Log, All);

void USelfTest_ErrorLogCapture::RunTest_Implementation(UModularTestSuite* Suite)
{
	// Mark xfail first so the test reports XFAIL even if the capture check fails fatally.
	MarkExpectedFailure(TEXT("Deliberately captured UE_LOGF error to verify FErrorLogCapture"));

	int32 ErrorsBefore = GetExecutionInfo().GetErrorTotal();

	// Fire a UE_LOGF(Error) from a non-LogModularTest category.
	// FErrorLogCapture attributes this to us at Serialize time via the atomic pointer.
	UE_LOGF(LogErrorCaptureTest, Error, "Deliberate error for self-test");

	int32 ErrorsAfter = GetExecutionInfo().GetErrorTotal();
	TEST_REQUIRE_TRUE(TEXT("UE_LOGF(Error) captured by FErrorLogCapture"), ErrorsAfter > ErrorsBefore);
}

bool USelfTest_LogOutputDeviceDroppedWhenTolerant::ShouldFailOnIgnoreListedErrors_Implementation() const
{
	return false;
}

void USelfTest_LogOutputDeviceDroppedWhenTolerant::RunTest_Implementation(UModularTestSuite* Suite)
{
	const int32 ErrorsBeforeReal = GetExecutionInfo().GetErrorTotal();

	UE_LOGF(LogErrorCaptureTest, Error, "Non-ignored category: a tolerant test must still fail on this");

	const bool bNonIgnoredCaptured = GetExecutionInfo().GetErrorTotal() > ErrorsBeforeReal;

	// Drop the deliberate error so this test's own result reflects only the assertions below.
	ClearDiagnostics();

	AssertTrue(TEXT("Non-ignored Error still fails a tolerant test"), bNonIgnoredCaptured);

	const int32 ErrorsBeforeIgnored = GetExecutionInfo().GetErrorTotal();
	const int32 WarningsBeforeIgnored = GetExecutionInfo().GetWarningTotal();

	UE_LOGF(LogOutputDevice, Error, "Ensure-floor category: dropped for a tolerant test");

	AssertTrue(TEXT("LogOutputDevice Error is dropped for a tolerant test"), GetExecutionInfo().GetErrorTotal() == ErrorsBeforeIgnored);
	AssertTrue(TEXT("LogOutputDevice stays a full drop, not a downgrade"), GetExecutionInfo().GetWarningTotal() == WarningsBeforeIgnored);

	AssertFalse(TEXT("E2E suite is tolerant by default"), GetDefault<UE2EModularTestSuite>()->ShouldFailOnIgnoreListedErrors());
	AssertTrue(TEXT("Default suite stays strict"), GetDefault<UDefaultModularTestSuite>()->ShouldFailOnIgnoreListedErrors());
}

bool USelfTest_EnsureFailsWhenTolerant::ShouldFailOnIgnoreListedErrors_Implementation() const
{
	return false;
}

void USelfTest_EnsureFailsWhenTolerant::RunTest_Implementation(UModularTestSuite* Suite)
{
	const int32 ErrorsBefore = GetExecutionInfo().GetErrorTotal();

	// A real ensure emits its own LogOutputDevice Error line and broadcasts OnEnsureFailed; simulate both to prove the
	// floor counts the failure exactly once - the log line is dropped, the floor adds one.
	UE_LOGF(LogOutputDevice, Error, "Simulated ensure log line");
	FCoreDelegates::OnEnsureFailed.Broadcast("self-test ensure", "ModularTestSelfTests.cpp", 0, TEXT("self-test ensure"), TEXT("self-test ensure"));

	const int32 ErrorsAdded = GetExecutionInfo().GetErrorTotal() - ErrorsBefore;

	// Drop the injected errors so this test's own result reflects only the assertion below.
	ClearDiagnostics();

	AssertEqual_Int(TEXT("A tolerant test counts an ensure exactly once"), ErrorsAdded, 1);
}

void USelfTest_EnsureFailsWhenStrict::RunTest_Implementation(UModularTestSuite* Suite)
{
	const int32 ErrorsBefore = GetExecutionInfo().GetErrorTotal();

	UE_LOGF(LogOutputDevice, Error, "Simulated ensure log line");
	FCoreDelegates::OnEnsureFailed.Broadcast("self-test ensure", "ModularTestSelfTests.cpp", 0, TEXT("self-test ensure"), TEXT("self-test ensure"));

	const int32 ErrorsAdded = GetExecutionInfo().GetErrorTotal() - ErrorsBefore;

	// Drop the injected errors so this test's own result reflects only the assertion below.
	ClearDiagnostics();

	AssertEqual_Int(TEXT("A strict test counts an ensure exactly once"), ErrorsAdded, 1);
}

void USelfTest_EnvFingerprintLines::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	FConfigSection DevSettingsSection;
	DevSettingsSection.Add(FName(TEXT("SpectatorControllerIndices")), FConfigValue(TEXT("(0)")));

	FConfigSection WatchedSection;
	WatchedSection.Add(FName(TEXT("PlayNumberOfClients")), FConfigValue(TEXT("2")));
	WatchedSection.Add(FName(TEXT("RunUnderOneProcess")), FConfigValue(TEXT("True")));
	WatchedSection.Add(FName(TEXT("PlayNetMode")), FConfigValue(TEXT("PIE_Client")));
	WatchedSection.Add(FName(TEXT("bAutoCompileBlueprintsOnLaunch")), FConfigValue(TEXT("True")));
	WatchedSection.Add(FName(TEXT("AdditionalServerGameOptions")), FConfigValue(TEXT("")));
	WatchedSection.Add(FName(TEXT("AdditionalLaunchParameters")), FConfigValue(TEXT("")));

	FConfigSection UnwatchedSection;
	UnwatchedSection.Add(FName(TEXT("RecentlyOpenedTab")), FConfigValue(TEXT("Foo")));

	FConfigSection LongValueSection;
	LongValueSection.Add(FName(TEXT("BigValue")), FConfigValue(*FString::ChrN(300, TEXT('x'))));

	TMap<FString, FConfigSection> Sections;
	Sections.Add(TEXT("/Script/FakeGame.FakeDeveloperSettings"), DevSettingsSection);
	Sections.Add(TEXT("/Script/UnrealEd.LevelEditorPlaySettings"), WatchedSection);
	Sections.Add(TEXT("/Script/UnrealEd.EditorLayout"), UnwatchedSection);
	Sections.Add(TEXT("/Script/FakeGame.FakeLongDeveloperSettings"), LongValueSection);

	FConfigFile UserConfig;
	UserConfig.Append(MoveTemp(Sections));

	TArray<FString> WatchedList;
	WatchedList.Add(TEXT("/Script/UnrealEd.LevelEditorPlaySettings"));

	auto HasLineContaining = [](const TArray<FString>& Lines, const TCHAR* Needle)
	{
		for (const FString& Line : Lines)
		{
			if (Line.Contains(Needle))
			{
				return true;
			}
		}

		return false;
	};

	const TArray<FString> UnfilteredLines = UE::MTF::BuildConfigFingerprintLines(UserConfig, nullptr, WatchedList);

	AssertEqual_Int(TEXT("Unfiltered line count"), UnfilteredLines.Num(), 5);
	AssertTrue(TEXT("DeveloperSettings section reported by suffix"), HasLineContaining(UnfilteredLines, TEXT("SpectatorControllerIndices=(0)")));
	AssertTrue(TEXT("Watched key reported"), HasLineContaining(UnfilteredLines, TEXT("PlayNumberOfClients=2")));
	AssertFalse(TEXT("Unwatched section skipped"), HasLineContaining(UnfilteredLines, TEXT("RecentlyOpenedTab")));
	AssertFalse(TEXT("Unlisted key in key-watched section skipped"), HasLineContaining(UnfilteredLines, TEXT("bAutoCompileBlueprintsOnLaunch")));
	AssertFalse(TEXT("Empty value without a baseline default skipped"), HasLineContaining(UnfilteredLines, TEXT("AdditionalServerGameOptions")));
	AssertTrue(TEXT("Oversized value truncated"), HasLineContaining(UnfilteredLines, TEXT("xxx...")));

	FConfigSection BaselineWatchedSection;
	BaselineWatchedSection.Add(FName(TEXT("PlayNumberOfClients")), FConfigValue(TEXT("1")));
	BaselineWatchedSection.Add(FName(TEXT("RunUnderOneProcess")), FConfigValue(TEXT("true")));
	BaselineWatchedSection.Add(FName(TEXT("PlayNetMode")), FConfigValue(TEXT("PIE_Standalone")));
	BaselineWatchedSection.Add(FName(TEXT("PlayNetMode")), FConfigValue(TEXT("PIE_Client")));
	BaselineWatchedSection.Add(FName(TEXT("AdditionalLaunchParameters")), FConfigValue(TEXT("-nomcp")));

	TMap<FString, FConfigSection> BaselineSections;
	BaselineSections.Add(TEXT("/Script/UnrealEd.LevelEditorPlaySettings"), BaselineWatchedSection);

	FConfigFile Baseline;
	Baseline.Append(MoveTemp(BaselineSections));

	const TArray<FString> FilteredLines = UE::MTF::BuildConfigFingerprintLines(UserConfig, &Baseline, WatchedList);

	AssertTrue(TEXT("Value differing from baseline reported"), HasLineContaining(FilteredLines, TEXT("PlayNumberOfClients=2")));
	AssertFalse(TEXT("Value equal to baseline up to casing skipped"), HasLineContaining(FilteredLines, TEXT("RunUnderOneProcess")));
	AssertFalse(TEXT("Value matching any baseline entry of a multi-value key skipped"), HasLineContaining(FilteredLines, TEXT("PlayNetMode")));
	AssertTrue(TEXT("Empty value clearing a non-empty baseline default reported"), HasLineContaining(FilteredLines, TEXT("AdditionalLaunchParameters=")));
	AssertFalse(TEXT("Empty value without a baseline default stays skipped"), HasLineContaining(FilteredLines, TEXT("AdditionalServerGameOptions")));
	AssertTrue(TEXT("Section absent from baseline still reported"), HasLineContaining(FilteredLines, TEXT("SpectatorControllerIndices=(0)")));
#endif // WITH_MODULAR_TEST_RUNNER
}

#if WITH_MODULAR_TEST_RUNNER
// Scoped SuppressedLogEventBehavior override for stack-local captures; restores the prior value and the
// Engine config's Dirty bit on destruction.
class FScopedSuppressedBehaviorConfig
{
public:
	explicit FScopedSuppressedBehaviorConfig(const TCHAR* Behavior)
	{
		FConfigFile* EngineConfig = GConfig->FindConfigFile(GEngineIni);
		bEngineConfigWasDirty = EngineConfig && EngineConfig->Dirty;
		bHadValue = GConfig->GetString(TEXT("/Script/Engine.AutomationTestSettings"), TEXT("SuppressedLogEventBehavior"), SavedValue, GEngineIni);

		GConfig->SetString(TEXT("/Script/Engine.AutomationTestSettings"), TEXT("SuppressedLogEventBehavior"), Behavior, GEngineIni);
	}

	~FScopedSuppressedBehaviorConfig()
	{
		if (bHadValue)
		{
			GConfig->SetString(TEXT("/Script/Engine.AutomationTestSettings"), TEXT("SuppressedLogEventBehavior"), *SavedValue, GEngineIni);
		}
		else
		{
			GConfig->RemoveKey(TEXT("/Script/Engine.AutomationTestSettings"), TEXT("SuppressedLogEventBehavior"), GEngineIni);
		}

		FConfigFile* EngineConfig = GConfig->FindConfigFile(GEngineIni);
		if (EngineConfig)
		{
			EngineConfig->Dirty = bEngineConfigWasDirty;
		}
	}

private:
	FString SavedValue;
	bool bHadValue = false;
	bool bEngineConfigWasDirty = false;
};
#endif // WITH_MODULAR_TEST_RUNNER

void USelfTest_ConfigCategoryDowngradedOnlyWhenTolerant::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	FScopedSuppressedBehaviorConfig BehaviorConfig(TEXT("Warn"));
	const FString Section = TEXT("/Script/Engine.AutomationTestSettings");
	const FString Key = TEXT("ErrorLogCategoriesToIgnore");

	// SetArray dirties the Engine branch on inject AND restore; put the bit back so shutdown flush behavior is unchanged.
	FConfigFile* EngineConfig = GConfig->FindConfigFile(GEngineIni);
	const bool bEngineConfigWasDirty = EngineConfig && EngineConfig->Dirty;

	TArray<FString> SavedCategories;
	GConfig->GetArray(*Section, *Key, SavedCategories, GEngineIni);

	TArray<FString> InjectedCategories = SavedCategories;
	InjectedCategories.Add(TEXT("LogMTFSelfTestSynthetic"));
	GConfig->SetArray(*Section, *Key, InjectedCategories, GEngineIni);

	FErrorLogCapture Capture;

	GConfig->SetArray(*Section, *Key, SavedCategories, GEngineIni);

	if (EngineConfig)
	{
		EngineConfig->Dirty = bEngineConfigWasDirty;
	}

	UModularTest* TolerantInner = NewObject<USelfTest_LogOutputDeviceDroppedWhenTolerant>(GetTransientPackage());
	UModularTest* StrictInner = NewObject<USelfTest_ErrorLogCapture>(GetTransientPackage());

	Capture.SetCurrentTest(TolerantInner);
	Capture.Serialize(TEXT("Config-listed category fired against a tolerant test"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestSynthetic")));
	AssertEqual_Int(TEXT("Config-listed category records no error for a tolerant test"), TolerantInner->GetExecutionInfo().GetErrorTotal(), 0);
	AssertEqual_Int(TEXT("Config-listed category downgrades to one warning for a tolerant test"), TolerantInner->GetExecutionInfo().GetWarningTotal(), 1);

	const TArray<FAutomationExecutionEntry>& TolerantEntries = TolerantInner->GetExecutionInfo().GetEntries();
	AssertTrue(TEXT("Downgraded warning carries the ignore-listed prefix"), TolerantEntries.Num() == 1 && TolerantEntries[0].Event.Message.StartsWith(FErrorLogCapture::IgnoreListedPrefix));

	Capture.Serialize(TEXT("Unlisted category fired against a tolerant test"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestUnlisted")));
	AssertEqual_Int(TEXT("Unlisted category still fails a tolerant test"), TolerantInner->GetExecutionInfo().GetErrorTotal(), 1);

	Capture.SetCurrentTest(StrictInner);
	Capture.Serialize(TEXT("Config-listed category fired against a strict test"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestSynthetic")));
	AssertEqual_Int(TEXT("Config-listed category still fails a strict test"), StrictInner->GetExecutionInfo().GetErrorTotal(), 1);
	AssertEqual_Int(TEXT("Strict test gets no downgrade warning"), StrictInner->GetExecutionInfo().GetWarningTotal(), 0);

	Capture.SetCurrentTest(nullptr);
#else
	AddError(TEXT("Error-capture config test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

void USelfTest_ExpectedErrorDoesNotSpendCaptureBudget::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	FErrorLogCapture Capture;

	UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
	Inner->AddExpectedError(TEXT("ambient boot noise"), -1);

	Capture.SetCurrentTest(Inner);

	for (int32 Index = 0; Index < FErrorLogCapture::MaxCapturedErrors + 2; ++Index)
	{
		Capture.Serialize(TEXT("ambient boot noise"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestNoise")));
	}

	Capture.Serialize(TEXT("the one real failure"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestReal")));

	Capture.SetCurrentTest(nullptr);

	bool bRealErrorRecorded = false;
	for (const FAutomationExecutionEntry& Entry : Inner->GetExecutionInfo().GetEntries())
	{
		if (Entry.Event.Message.Contains(TEXT("the one real failure")))
		{
			bRealErrorRecorded = true;
		}
	}

	AssertTrue(TEXT("Real error survives a flood of expected ones"), bRealErrorRecorded);
#else
	AddError(TEXT("Expected-error budget test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

void USelfTest_ExpectedErrorTallyCountsPastCap::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	FErrorLogCapture Capture;

	const int32 Occurrences = FErrorLogCapture::MaxCapturedErrors + 2;

	UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
	Inner->AddExpectedError(TEXT("repeated boot warning"), Occurrences);

	Capture.SetCurrentTest(Inner);

	for (int32 Index = 0; Index < Occurrences; ++Index)
	{
		Capture.Serialize(TEXT("repeated boot warning"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestRepeat")));
	}

	Capture.SetCurrentTest(nullptr);

	AssertTrue(TEXT("Every match past the budget still tallies"), Inner->HasMetExpectedErrors());
#else
	AddError(TEXT("Expected-error tally test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

void USelfTest_UnexpectedErrorsStillCap::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	FErrorLogCapture Capture;

	UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());

	// A registered pattern none of the flood matches: without it the capture short-circuits on the
	// empty-mirror fast-out and a match loop that answered "expected" for everything would still pass.
	Inner->AddExpectedError(TEXT("a pattern nothing here matches"), -1);

	Capture.SetCurrentTest(Inner);

	for (int32 Index = 0; Index < FErrorLogCapture::MaxCapturedErrors + 5; ++Index)
	{
		Capture.Serialize(TEXT("unexpected failure"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestUncapped")));
	}

	Capture.SetCurrentTest(nullptr);

	AssertEqual_Int(TEXT("Unexpected errors cap with one marker entry"), Inner->GetExecutionInfo().GetErrorTotal(), FErrorLogCapture::MaxCapturedErrors + 1);
#else
	AddError(TEXT("Captured-error cap test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

void USelfTest_ExpectedErrorMatchesFlattenedText::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	FErrorLogCapture Capture;

	const int32 Occurrences = FErrorLogCapture::MaxCapturedErrors + 2;

	UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
	Inner->AddExpectedError(TEXT("split across lines"), Occurrences);

	Capture.SetCurrentTest(Inner);

	for (int32 Index = 0; Index < Occurrences; ++Index)
	{
		Capture.Serialize(TEXT("split across\nlines"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestMultiline")));
	}

	Capture.SetCurrentTest(nullptr);

	AssertTrue(TEXT("Multi-line message matches the pattern its flattened form matches"), Inner->HasMetExpectedErrors());
#else
	AddError(TEXT("Flattened-match test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

void USelfTest_SuspendedErrorDowngradedToWarning::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	FScopedSuppressedBehaviorConfig BehaviorConfig(TEXT("Warn"));
	FErrorLogCapture Capture;

	UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
	Capture.SetCurrentTest(Inner);

	Capture.SuspendCapture();
	Capture.Serialize(TEXT("Suspended error"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestSuspend")));
	Capture.ResumeCapture();

	AssertEqual_Int(TEXT("Test-owned suspend records no error"), Inner->GetExecutionInfo().GetErrorTotal(), 0);
	AssertEqual_Int(TEXT("Test-owned suspend records one warning"), Inner->GetExecutionInfo().GetWarningTotal(), 1);

	const TArray<FAutomationExecutionEntry>& InnerEntries = Inner->GetExecutionInfo().GetEntries();
	AssertTrue(TEXT("Downgraded warning carries the suspend prefix"), InnerEntries.Num() == 1 && InnerEntries[0].Event.Message.StartsWith(FErrorLogCapture::SuspendedPrefix));

	UModularTest* FrameworkInner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
	Capture.SetCurrentTest(FrameworkInner);

	Capture.SuspendCapture(EMTFSuppressionOwner::Framework);
	Capture.Serialize(TEXT("Framework-suspended error"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestSuspend")));
	Capture.ResumeCapture(EMTFSuppressionOwner::Framework);

	AssertEqual_Int(TEXT("Framework-owned suspend records no error"), FrameworkInner->GetExecutionInfo().GetErrorTotal(), 0);
	AssertEqual_Int(TEXT("Framework-owned suspend records no warning"), FrameworkInner->GetExecutionInfo().GetWarningTotal(), 0);

	Capture.SetCurrentTest(nullptr);
#else
	AddError(TEXT("Suspend-downgrade test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

void USelfTest_SuspendedEnsureDowngradedToWarning::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	FScopedSuppressedBehaviorConfig BehaviorConfig(TEXT("Warn"));
	FErrorLogCapture Capture;

	UModularTest* Inner = NewObject<USelfTest_LogOutputDeviceDroppedWhenTolerant>(GetTransientPackage());
	Capture.SetCurrentTest(Inner);

	Capture.SuspendCapture();
	Capture.HandleEnsureFailed("self-test ensure", "ModularTestSelfTests.cpp", 0, TEXT("self-test ensure"), TEXT("self-test ensure"));
	Capture.ResumeCapture();

	AssertEqual_Int(TEXT("Suspended ensure records no error"), Inner->GetExecutionInfo().GetErrorTotal(), 0);
	AssertEqual_Int(TEXT("Suspended ensure records one warning"), Inner->GetExecutionInfo().GetWarningTotal(), 1);

	const TArray<FAutomationExecutionEntry>& InnerEntries = Inner->GetExecutionInfo().GetEntries();
	AssertTrue(TEXT("Downgraded ensure carries the suspend prefix"), InnerEntries.Num() == 1 && InnerEntries[0].Event.Message.StartsWith(FErrorLogCapture::SuspendedPrefix));

	UModularTest* FrameworkInner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
	Capture.SetCurrentTest(FrameworkInner);

	Capture.SuspendCapture(EMTFSuppressionOwner::Framework);
	Capture.HandleEnsureFailed("self-test ensure", "ModularTestSelfTests.cpp", 0, TEXT("self-test ensure"), TEXT("self-test ensure"));
	Capture.ResumeCapture(EMTFSuppressionOwner::Framework);

	AssertEqual_Int(TEXT("Framework-suspended ensure records no error"), FrameworkInner->GetExecutionInfo().GetErrorTotal(), 0);
	AssertEqual_Int(TEXT("Framework-suspended ensure records no warning"), FrameworkInner->GetExecutionInfo().GetWarningTotal(), 0);

	Capture.SetCurrentTest(nullptr);
#else
	AddError(TEXT("Suspend-downgrade ensure test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

void USelfTest_AmbientWarningCaptureWhenEnabled::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	const FString Section = TEXT("/Script/Engine.AutomationTestSettings");
	const FString BoolKey = TEXT("bCaptureWarningLogs");
	const FString ListKey = TEXT("WarningLogCategoriesToIgnore");

	// SetBool/SetArray dirty the Engine branch on inject AND restore; put the bit back so shutdown flush behavior is unchanged.
	FConfigFile* EngineConfig = GConfig->FindConfigFile(GEngineIni);
	const bool bEngineConfigWasDirty = EngineConfig && EngineConfig->Dirty;

	bool bSavedCaptureWarnings = false;
	GConfig->GetBool(*Section, *BoolKey, bSavedCaptureWarnings, GEngineIni);

	TArray<FString> SavedIgnored;
	GConfig->GetArray(*Section, *ListKey, SavedIgnored, GEngineIni);

	GConfig->SetBool(*Section, *BoolKey, true, GEngineIni);
	TArray<FString> InjectedIgnored = SavedIgnored;
	InjectedIgnored.Add(TEXT("LogMTFSelfTestIgnoredWarning"));
	GConfig->SetArray(*Section, *ListKey, InjectedIgnored, GEngineIni);

	FErrorLogCapture EnabledCapture;

	GConfig->SetBool(*Section, *BoolKey, bSavedCaptureWarnings, GEngineIni);
	GConfig->SetArray(*Section, *ListKey, SavedIgnored, GEngineIni);

	if (EngineConfig)
	{
		EngineConfig->Dirty = bEngineConfigWasDirty;
	}

	UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
	EnabledCapture.SetCurrentTest(Inner);

	EnabledCapture.Serialize(TEXT("Ambient warning"), ELogVerbosity::Warning, FName(TEXT("LogMTFSelfTestWarning")));
	AssertEqual_Int(TEXT("Enabled capture records an ambient warning"), Inner->GetExecutionInfo().GetWarningTotal(), 1);

	EnabledCapture.Serialize(TEXT("Ignored ambient warning"), ELogVerbosity::Warning, FName(TEXT("LogMTFSelfTestIgnoredWarning")));
	AssertEqual_Int(TEXT("Ignore-listed warning category is dropped"), Inner->GetExecutionInfo().GetWarningTotal(), 1);

	AssertEqual_Int(TEXT("Ambient warnings never record as errors"), Inner->GetExecutionInfo().GetErrorTotal(), 0);

	UModularTest* CapInner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
	EnabledCapture.SetCurrentTest(CapInner);

	for (int32 Index = 0; Index < FErrorLogCapture::MaxCapturedAmbientWarnings + 5; ++Index)
	{
		EnabledCapture.Serialize(TEXT("Ambient spew"), ELogVerbosity::Warning, FName(TEXT("LogMTFSelfTestWarning")));
	}

	AssertEqual_Int(TEXT("Ambient records cap with one marker entry"), CapInner->GetExecutionInfo().GetWarningTotal(), FErrorLogCapture::MaxCapturedAmbientWarnings + 1);

	EnabledCapture.SetCurrentTest(nullptr);

	// Pin the off state explicitly; the project ini may legitimately enable capture someday.
	GConfig->SetBool(*Section, *BoolKey, false, GEngineIni);

	FErrorLogCapture DarkCapture;

	GConfig->SetBool(*Section, *BoolKey, bSavedCaptureWarnings, GEngineIni);

	if (EngineConfig)
	{
		EngineConfig->Dirty = bEngineConfigWasDirty;
	}

	UModularTest* DarkInner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
	DarkCapture.SetCurrentTest(DarkInner);

	DarkCapture.Serialize(TEXT("Ambient warning while dark"), ELogVerbosity::Warning, FName(TEXT("LogMTFSelfTestWarning")));
	AssertEqual_Int(TEXT("Capture built with the bool off records no warnings"), DarkInner->GetExecutionInfo().GetWarningTotal(), 0);

	DarkCapture.SetCurrentTest(nullptr);
#else
	AddError(TEXT("Warning-capture config test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

void USelfTest_SuppressedWarningCap::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	FScopedSuppressedBehaviorConfig BehaviorConfig(TEXT("Warn"));
	FErrorLogCapture Capture;

	UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
	Capture.SetCurrentTest(Inner);

	Capture.SuspendCapture();
	for (int32 Index = 0; Index < FErrorLogCapture::MaxCapturedSuppressed + 5; ++Index)
	{
		Capture.Serialize(TEXT("Suspended spew"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestSuspend")));
	}
	Capture.ResumeCapture();

	AssertEqual_Int(TEXT("Suppressed records cap with one marker entry"), Inner->GetExecutionInfo().GetWarningTotal(), FErrorLogCapture::MaxCapturedSuppressed + 1);

	Capture.SetCurrentTest(nullptr);
#else
	AddError(TEXT("Suppressed-cap test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

void USelfTest_SuppressedBehaviorKnob::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	{
		FScopedSuppressedBehaviorConfig BehaviorConfig(TEXT("Drop"));
		FErrorLogCapture Capture;

		UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
		Capture.SetCurrentTest(Inner);

		Capture.SuspendCapture();
		Capture.Serialize(TEXT("Suspended error"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestSuspend")));
		Capture.HandleEnsureFailed("self-test ensure", "ModularTestSelfTests.cpp", 0, TEXT("self-test ensure"), TEXT("self-test ensure"));
		Capture.ResumeCapture();

		AssertEqual_Int(TEXT("Drop attaches no error"), Inner->GetExecutionInfo().GetErrorTotal(), 0);
		AssertEqual_Int(TEXT("Drop attaches no warning"), Inner->GetExecutionInfo().GetWarningTotal(), 0);

		Capture.SetCurrentTest(nullptr);
	}

	{
		FScopedSuppressedBehaviorConfig BehaviorConfig(TEXT("Error"));
		FErrorLogCapture Capture;

		UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
		Capture.SetCurrentTest(Inner);

		Capture.SuspendCapture();
		Capture.Serialize(TEXT("Suspended error"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestSuspend")));
		Capture.ResumeCapture();

		AssertEqual_Int(TEXT("Error escalates the suppressed record"), Inner->GetExecutionInfo().GetErrorTotal(), 1);
		AssertEqual_Int(TEXT("Error records no warning"), Inner->GetExecutionInfo().GetWarningTotal(), 0);

		Capture.SetCurrentTest(nullptr);
	}
#else
	AddError(TEXT("Behavior-knob test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

void USelfTest_ExpectedErrorNotDowngradedToWarning::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	FScopedSuppressedBehaviorConfig BehaviorConfig(TEXT("Warn"));
	FErrorLogCapture Capture;

	UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
	Inner->AddExpectedError(TEXT("declared expected spew"), 0);
	Capture.SetCurrentTest(Inner);

	Capture.SuspendCapture();
	Capture.Serialize(TEXT("declared expected spew from the fixture"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestSuspend")));
	Capture.Serialize(TEXT("undeclared spew"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestSuspend")));
	Capture.ResumeCapture();

	AssertEqual_Int(TEXT("Declared-expected suspended error records no error"), Inner->GetExecutionInfo().GetErrorTotal(), 0);
	AssertEqual_Int(TEXT("Only the undeclared suspended error downgrades"), Inner->GetExecutionInfo().GetWarningTotal(), 1);

	const TArray<FAutomationExecutionEntry>& InnerEntries = Inner->GetExecutionInfo().GetEntries();
	AssertTrue(TEXT("Surviving warning is the undeclared one"), InnerEntries.Num() == 1 && InnerEntries[0].Event.Message.Contains(TEXT("undeclared spew")));

	// Suspended fires drop without counting, so the at-least-once pattern stays unmet.
	AssertFalse(TEXT("Suspended fires never satisfy occurrence counting"), Inner->HasMetExpectedErrors());

	UModularTest* SuppressAllInner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
	SuppressAllInner->AddExpectedError(TEXT("quiet ensure"), -1);
	Capture.SetCurrentTest(SuppressAllInner);

	Capture.SuspendCapture();
	Capture.HandleEnsureFailed("self-test ensure", "ModularTestSelfTests.cpp", 0, TEXT("quiet ensure fired"), TEXT("quiet ensure fired"));
	Capture.ResumeCapture();

	AssertEqual_Int(TEXT("Suppress-all declaration silences a suspended ensure"), SuppressAllInner->GetExecutionInfo().GetWarningTotal(), 0);
	AssertEqual_Int(TEXT("Suppress-all declaration records no error either"), SuppressAllInner->GetExecutionInfo().GetErrorTotal(), 0);

	Capture.SetCurrentTest(nullptr);
#else
	AddError(TEXT("Expected-error downgrade test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

void USelfTest_DeferredWindowBuffersUnownedErrors::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	const FString Section = TEXT("/Script/Engine.AutomationTestSettings");
	const FString Key = TEXT("ErrorLogCategoriesToIgnore");

	// SetArray dirties the Engine branch on inject AND restore; put the bit back so shutdown flush behavior is unchanged.
	FConfigFile* EngineConfig = GConfig->FindConfigFile(GEngineIni);
	const bool bEngineConfigWasDirty = EngineConfig && EngineConfig->Dirty;

	TArray<FString> SavedCategories;
	GConfig->GetArray(*Section, *Key, SavedCategories, GEngineIni);

	TArray<FString> InjectedCategories = SavedCategories;
	InjectedCategories.Add(TEXT("LogMTFSelfTestSynthetic"));
	GConfig->SetArray(*Section, *Key, InjectedCategories, GEngineIni);

	FErrorLogCapture Capture;

	GConfig->SetArray(*Section, *Key, SavedCategories, GEngineIni);

	if (EngineConfig)
	{
		EngineConfig->Dirty = bEngineConfigWasDirty;
	}

	Capture.Serialize(TEXT("Fired before any window"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestUnlisted")));

	Capture.BeginDeferredWindow(/*bTolerateIgnoreListedErrors=*/true);
	Capture.Serialize(TEXT("Buffered error"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestUnlisted")));
	Capture.Serialize(TEXT("Warning is never buffered"), ELogVerbosity::Warning, FName(TEXT("LogMTFSelfTestUnlisted")));
	Capture.Serialize(TEXT("Ignore-listed category dropped by a tolerant window"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestSynthetic")));

	Capture.SuspendCapture();
	Capture.Serialize(TEXT("Suspended error is not buffered"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestUnlisted")));
	Capture.ResumeCapture();

	Capture.HandleEnsureFailed("self-test ensure", "ModularTestSelfTests.cpp", 0, TEXT("window ensure fired"), TEXT("window ensure fired"));

	int32 DroppedCount = 0;
	TArray<FMTFDeferredLogRecord> Records = Capture.DrainDeferredWindow(DroppedCount);

	AssertEqual_Int(TEXT("Window buffers the unowned error and the ensure"), Records.Num(), 2);
	AssertEqual_Int(TEXT("Nothing dropped below the cap"), DroppedCount, 0);
	AssertTrue(TEXT("Buffered error keeps category and message"), Records.Num() == 2 && Records[0].Category == FName(TEXT("LogMTFSelfTestUnlisted")) && Records[0].Message == TEXT("Buffered error"));
	AssertTrue(TEXT("Buffered ensure has no category and formatted text"), Records.Num() == 2 && Records[1].Category.IsNone() && Records[1].Message.Contains(TEXT("window ensure fired")));

	Capture.Serialize(TEXT("Fired after the drain"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestUnlisted")));

	int32 PostDrainDropped = 0;
	AssertEqual_Int(TEXT("A drained window buffers nothing further"), Capture.DrainDeferredWindow(PostDrainDropped).Num(), 0);

	Capture.BeginDeferredWindow(/*bTolerateIgnoreListedErrors=*/false);
	Capture.Serialize(TEXT("Ignore-listed category kept by a strict window"), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestSynthetic")));

	for (int32 RecordIndex = 0; RecordIndex < FErrorLogCapture::MaxDeferredRecords + 4; ++RecordIndex)
	{
		Capture.Serialize(*FString::Printf(TEXT("Ring entry %d"), RecordIndex), ELogVerbosity::Error, FName(TEXT("LogMTFSelfTestUnlisted")));
	}

	int32 RingDropped = 0;
	TArray<FMTFDeferredLogRecord> RingRecords = Capture.DrainDeferredWindow(RingDropped);

	AssertEqual_Int(TEXT("Ring caps at the record limit"), RingRecords.Num(), FErrorLogCapture::MaxDeferredRecords);
	AssertEqual_Int(TEXT("Ring counts the evicted records"), RingDropped, 5);
	AssertTrue(TEXT("Ring keeps the newest record"), RingRecords.Num() > 0 && RingRecords.Last().Message == FString::Printf(TEXT("Ring entry %d"), FErrorLogCapture::MaxDeferredRecords + 3));
	AssertTrue(TEXT("Ring evicts the strict-window record first"), RingRecords.Num() > 0 && RingRecords[0].Message.StartsWith(TEXT("Ring entry")));
#else
	AddError(TEXT("Deferred-window test requires WITH_MODULAR_TEST_RUNNER"));
#endif
}

void USelfTest_RequireEqualName::RunTest_Implementation(UModularTestSuite* Suite)
{
	{
		UModularTest* Inner = NewObject<USelfTest_RequireEqualName>(GetTransientPackage());
		Inner->RequireEqual_Name(TEXT("Same names"), FName("TestName"), FName("TestName"));
		AssertFalse(TEXT("RequireEqual_Name pass has no fatal"), Inner->HasFatalFailure());
	}

	{
		UModularTest* Inner = NewObject<USelfTest_RequireEqualName>(GetTransientPackage());
		Inner->RequireEqual_Name(TEXT("Different names"), FName("Foo"), FName("Bar"));
		AssertTrue(TEXT("RequireEqual_Name fail is fatal"), Inner->HasFatalFailure());
		AssertTrue(TEXT("RequireEqual_Name fail has errors"), Inner->HasErrors());
	}
}

void USelfTestSpec_ExpectedErrors::Define()
{
	Describe(TEXT("AddExpectedError"), [this]()
	{
		It(TEXT("suppresses a matching error entirely"), [this]()
		{
			UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
			Inner->AddExpectedError(TEXT("known issue"), -1);
			Inner->AddError(TEXT("known issue: placeholder"));

			AssertFalse(TEXT("Matched error is not stored"), Inner->HasErrors());
			AssertFalse(TEXT("No unexpected errors when pattern matches"), Inner->HasUnexpectedErrors());
		});

		It(TEXT("flags a non-matching error as unexpected"), [this]()
		{
			UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
			Inner->AddExpectedError(TEXT("known issue"), -1);
			Inner->AddError(TEXT("surprise bug"));

			AssertTrue(TEXT("Surprise error is unexpected"), Inner->HasUnexpectedErrors());
		});

		It(TEXT("flags unexpected when mixed with expected"), [this]()
		{
			UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
			Inner->AddExpectedError(TEXT("known"), -1);
			Inner->AddError(TEXT("known problem"));
			Inner->AddError(TEXT("new regression"));

			AssertTrue(TEXT("Has unexpected when mixed"), Inner->HasUnexpectedErrors());
		});

		It(TEXT("occurrences=0 is at-least-once and is met when fired"), [this]()
		{
			UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
			Inner->AddExpectedError(TEXT("expected once"), 0);
			Inner->AddError(TEXT("expected once"));

			AssertTrue(TEXT("At-least-once met"), Inner->HasMetExpectedErrors());
		});

		It(TEXT("occurrences=0 is at-least-once and is unmet when never fired"), [this]()
		{
			UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
			Inner->AddExpectedError(TEXT("never fires"), 0);

			AssertFalse(TEXT("At-least-once not met when never seen"), Inner->HasMetExpectedErrors());
		});

		It(TEXT("occurrences=-1 is suppress-only and still passes when never fired"), [this]()
		{
			UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
			Inner->AddExpectedError(TEXT("optional noise"), -1);

			AssertTrue(TEXT("Suppress-only passes when never seen"), Inner->HasMetExpectedErrors());
		});

		It(TEXT("exact count is met with the exact number of occurrences"), [this]()
		{
			UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
			Inner->AddExpectedError(TEXT("counted"), 2);
			Inner->AddError(TEXT("counted error 1"));
			Inner->AddError(TEXT("counted error 2"));

			AssertTrue(TEXT("Exact count=2 met with 2 occurrences"), Inner->HasMetExpectedErrors());
		});

		It(TEXT("exact count is unmet with fewer occurrences"), [this]()
		{
			UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
			Inner->AddExpectedError(TEXT("counted"), 2);
			Inner->AddError(TEXT("counted error 1"));

			AssertFalse(TEXT("Exact count=2 not met with 1 occurrence"), Inner->HasMetExpectedErrors());
		});

		It(TEXT("real errors are unexpected when no patterns are registered"), [this]()
		{
			UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());
			Inner->AddError(TEXT("real error"));

			AssertTrue(TEXT("All errors unexpected when no patterns registered"), Inner->HasUnexpectedErrors());
		});

		It(TEXT("a fresh instance has no errors and meets expectations vacuously"), [this]()
		{
			UModularTest* Inner = NewObject<UExpectedErrorHarness>(GetTransientPackage());

			AssertFalse(TEXT("No unexpected errors on fresh instance"), Inner->HasUnexpectedErrors());
			AssertTrue(TEXT("HasMetExpectedErrors true when no patterns"), Inner->HasMetExpectedErrors());
		});
	});
}

bool USelfTest_PhaseTimeout::ShouldSkip_Implementation(FString& OutReason) const
{
	if (UE::MTF::AreTimeoutsSuppressed())
	{
		OutReason = TEXT("Timeouts are suppressed; test would never complete");
		return true;
	}
	return false;
}

float USelfTest_PhaseTimeout::GetPhaseTimeout_Implementation() const
{
	return 0.05f;
}

void USelfTest_PhaseTimeout::RunTest_Implementation(UModularTestSuite* Suite)
{
	MarkExpectedFailure(TEXT("Intentional timeout to verify soft/hard timeout mechanism"));
}

bool USelfTest_PhaseTimeout::IsTestComplete_Implementation()
{
	return false;
}

void UHotBucketCountSuite::SetupTestSuite_Implementation()
{
	++SetupCount;
}

void UHotBucketCountSuite::TeardownTestSuite_Implementation()
{
	++TeardownCount;
}

TSubclassOf<UModularTestSuite> USelfTest_HotBucketReuse::GetTestSuite_Implementation() const
{
	return UHotBucketCountSuite::StaticClass();
}

TArray<FName> USelfTest_HotBucketReuse::GetParameterNames_Implementation() const
{
	return { FName(TEXT("A")), FName(TEXT("B")) };
}

void USelfTest_HotBucketReuse::RunTest_Implementation(UModularTestSuite* Suite)
{
	UHotBucketCountSuite* Typed = Cast<UHotBucketCountSuite>(Suite);
	TEST_REQUIRE_TRUE(TEXT("Suite cast succeeds"), Typed != nullptr);

	if (UE::MTF::IsEnvRecycleRequested(*Suite))
	{
		AddMessage(TEXT("Env recycle forced; shared-bucket reuse is not the mode under test; nothing to verify."));
		return;
	}

	AssertEqual_Int(TEXT("Setup fired exactly once regardless of dispatch count"), Typed->SetupCount, 1);
	AssertEqual_Int(TEXT("Teardown has not fired mid-bucket"), Typed->TeardownCount, 0);
}

void USelfTest_Telemetry::RunTest_Implementation(UModularTestSuite* Suite)
{
	const int32 TelemetryBefore = GetExecutionInfo().TelemetryItems.Num();

	AddTelemetryData(TEXT("frames_rendered"), 42.0, TEXT("SelfTest"));

	const FAutomationTestExecutionInfo& Info = GetExecutionInfo();
	AssertEqual_Int(TEXT("One telemetry entry added"), Info.TelemetryItems.Num(), TelemetryBefore + 1);
	TEST_REQUIRE_TRUE(TEXT("Telemetry entry exists"), Info.TelemetryItems.Num() > TelemetryBefore);

	const FAutomationTelemetryData& Entry = Info.TelemetryItems.Last();
	AssertEqual_String(TEXT("DataPoint matches"), Entry.DataPoint, TEXT("frames_rendered"));
	AssertEqual_Float(TEXT("Measurement matches"), static_cast<float>(Entry.Measurement), 42.0f);
	AssertEqual_String(TEXT("Context matches"), Entry.Context, TEXT("SelfTest"));
}

void USelfTest_Analytics::RunTest_Implementation(UModularTestSuite* Suite)
{
	const int32 AnalyticsBefore = GetExecutionInfo().AnalyticsItems.Num();

	AddAnalyticsItem(TEXT("loaded asset X"));
	AddAnalyticsItem(TEXT("loaded asset Y"));

	const FAutomationTestExecutionInfo& Info = GetExecutionInfo();
	AssertEqual_Int(TEXT("Two analytics entries added"), Info.AnalyticsItems.Num(), AnalyticsBefore + 2);
	TEST_REQUIRE_TRUE(TEXT("Analytics entries exist"), Info.AnalyticsItems.Num() >= AnalyticsBefore + 2);

	AssertEqual_String(TEXT("First item content"), Info.AnalyticsItems[AnalyticsBefore], TEXT("loaded asset X"));
	AssertEqual_String(TEXT("Second item content"), Info.AnalyticsItems[AnalyticsBefore + 1], TEXT("loaded asset Y"));
}

FString USelfTest_FilterStub::GetTags_Implementation() const
{
	return StubTags;
}

FText USelfTest_FilterStub::GetDisplayName_Implementation() const
{
	return FText::FromString(StubName.IsEmpty() ? TEXT("FilterStub") : StubName);
}

void USelfTest_FilterStub::RunTest_Implementation(UModularTestSuite* Suite)
{
}

void USelfTest_NameFilter::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	USelfTest_FilterStub* Stub = NewObject<USelfTest_FilterStub>(GetTransientPackage());

	{
		TUniquePtr<FModularTestFilter> Filter = FModularTestRunParams::CreateNameFilter(TEXT("ApplyLinearImpulse"));
		AssertTrue(TEXT("Filter matches inner It path"),
			Filter->PassesFilter({ Stub, TEXTVIEW("ModularTest.SG.Default.SGPhysicsSpec.has_dynamics.ApplyLinearImpulse") }));
		AssertFalse(TEXT("Filter rejects outer Spec class name when only inner-path matches"),
			Filter->PassesFilter({ Stub, TEXTVIEW("ModularTest.SG.Default.SGPhysicsSpec") }));
		AssertFalse(TEXT("Filter rejects unrelated inner It"),
			Filter->PassesFilter({ Stub, TEXTVIEW("ModularTest.SG.Default.SGPhysicsSpec.has_dynamics.OtherIt") }));
	}

	{
		TUniquePtr<FModularTestFilter> Filter = FModularTestRunParams::CreateNameFilter(TEXT("SGPhysicsSpec"));
		AssertTrue(TEXT("Filter on Spec class accepts inner It under has_dynamics"),
			Filter->PassesFilter({ Stub, TEXTVIEW("ModularTest.SG.Default.SGPhysicsSpec.has_dynamics.ApplyLinearImpulse") }));
		AssertTrue(TEXT("Filter on Spec class accepts inner It under has_collision"),
			Filter->PassesFilter({ Stub, TEXTVIEW("ModularTest.SG.Default.SGPhysicsSpec.has_collision.SomeOther") }));
	}

	{
		TUniquePtr<FModularTestFilter> Filter = FModularTestRunParams::CreateNameFilter(TEXT("has_dynamics"));
		AssertTrue(TEXT("Filter on Describe prefix accepts Its under that scope"),
			Filter->PassesFilter({ Stub, TEXTVIEW("ModularTest.SG.Default.SGPhysicsSpec.has_dynamics.ApplyLinearImpulse") }));
		AssertFalse(TEXT("Filter on Describe prefix rejects Its under other scopes"),
			Filter->PassesFilter({ Stub, TEXTVIEW("ModularTest.SG.Default.SGPhysicsSpec.has_collision.SomeOther") }));
	}
#endif
}

void USelfTest_TagsDirectRegisterApplies::RunTest_Implementation(UModularTestSuite* Suite)
{
	const FString SyntheticName = TEXT("MTFSelfTest.Synthetic.DirectRegisterProbe");
	const FString MarkerTag = TEXT("[MTFSTags_DirectMarker]");

	FAutomationTestFramework& Framework = FAutomationTestFramework::Get();

	Framework.RegisterAutomationTestTags(SyntheticName, MarkerTag);

	{
		TArray<FString> Matched;
		Framework.GetTestFullNamesMatchingTagPattern(Matched, MarkerTag);
		AssertTrue(TEXT("Direct register: synthetic name appears in pattern match"), Matched.Contains(SyntheticName));
	}

	Framework.UnregisterAutomationTestTags(SyntheticName);

	{
		TArray<FString> Matched;
		Framework.GetTestFullNamesMatchingTagPattern(Matched, MarkerTag);
		AssertFalse(TEXT("After unregister: synthetic name no longer matches"), Matched.Contains(SyntheticName));
	}
}

void USelfTest_TagFilterCVarPlumbing::RunTest_Implementation(UModularTestSuite* Suite)
{
	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Automation.TestTagGlobalFilter"));
	AssertTrue(TEXT("Automation.TestTagGlobalFilter CVar is registered"), CVar != nullptr);
	if (!CVar)
	{
		return;
	}

	{
		FScopedCVar<const TCHAR*> ScopedOverride(TEXT("Automation.TestTagGlobalFilter"), TEXT("[MTFSTags_CVarSentinel]"));
		AssertEqual_String(TEXT("CVar reads back the value we set"), CVar->GetString(), FString(TEXT("[MTFSTags_CVarSentinel]")));
	}
}

void USelfTest_BackendOverride::RunTest_Implementation(UModularTestSuite* Suite)
{
	// The override is process-global; leaking it would poison every later test's backend resolution.
	ON_SCOPE_EXIT{ UMTFEnv::SetRequestedBackendOverride(TOptional<EMTFBackend>()); };

	const EMTFBackend Baseline = UMTFEnv::GetRequestedBackend();

	UMTFEnv::SetRequestedBackendOverride(EMTFBackend::MultiProcess);
	AssertTrue(TEXT("Override forces MultiProcess"), UMTFEnv::GetRequestedBackend() == EMTFBackend::MultiProcess);

	UMTFEnv::SetRequestedBackendOverride(EMTFBackend::InProcess);
	AssertTrue(TEXT("Override forces InProcess"), UMTFEnv::GetRequestedBackend() == EMTFBackend::InProcess);

	UMTFEnv::SetRequestedBackendOverride(TOptional<EMTFBackend>());
	AssertTrue(TEXT("Clearing the override restores the cmdline fallback"), UMTFEnv::GetRequestedBackend() == Baseline);
}

void USelfTest_TimeoutsSuppressedOverride::RunTest_Implementation(UModularTestSuite* Suite)
{
	// The override is process-global; the host may hold its own value, so the exit restores rather than clears.
	const TOptional<bool> SavedOverride = UE::MTF::GetTimeoutsSuppressedOverride();
	ON_SCOPE_EXIT{ UE::MTF::SetTimeoutsSuppressedOverride(SavedOverride); };

	UE::MTF::SetTimeoutsSuppressedOverride(TOptional<bool>());

	// Arm the accessor's static cmdline cache before the first override write so the test proves the override is consulted outside it.
	const bool bBaseline = UE::MTF::AreTimeoutsSuppressed();

	UE::MTF::SetTimeoutsSuppressedOverride(true);
	AssertTrue(TEXT("Override forces suppression on"), UE::MTF::AreTimeoutsSuppressed());

	UE::MTF::SetTimeoutsSuppressedOverride(false);
	AssertFalse(TEXT("An explicit false beats the cmdline flag"), UE::MTF::AreTimeoutsSuppressed());

	UE::MTF::SetTimeoutsSuppressedOverride(TOptional<bool>());
	AssertTrue(TEXT("Clearing the override restores the cmdline fallback"), UE::MTF::AreTimeoutsSuppressed() == bBaseline);
}

void USelfTest_TimeoutScaleOverride::RunTest_Implementation(UModularTestSuite* Suite)
{
	// The override is process-global; the host may hold its own value, so the exit restores rather than clears.
	const TOptional<double> SavedOverride = UE::MTF::GetTimeoutScaleOverride();
	ON_SCOPE_EXIT{ UE::MTF::SetTimeoutScaleOverride(SavedOverride); };

	UE::MTF::SetTimeoutScaleOverride(TOptional<double>());

	// Arm the accessor's static cmdline cache before the first override write so the test proves the override is consulted outside it.
	const double Baseline = UE::MTF::GetEffectiveTimeoutScale();

	UE::MTF::SetTimeoutScaleOverride(4.0);
	AssertEqual_Float(TEXT("Override beats the cmdline/settings max"), UE::MTF::GetEffectiveTimeoutScale(), 4.0f);

	{
		// Swallows the guard ensure before it reaches the log; the raw header and callstack would otherwise trip CI log scrapers. Non-matching ensures still report.
		FEnsureScope EnsureScope([](const FEnsureHandlerArgs& Args) { return FCStringAnsi::Strstr(Args.Expression, "Override.GetValue()") != nullptr; });

		UE::MTF::SetTimeoutScaleOverride(0.0);
		AssertEqual_Float(TEXT("A zero scale is rejected and the prior override stands"), UE::MTF::GetEffectiveTimeoutScale(), 4.0f);

		UE::MTF::SetTimeoutScaleOverride(-1.0);
		AssertEqual_Float(TEXT("A negative scale is rejected and the prior override stands"), UE::MTF::GetEffectiveTimeoutScale(), 4.0f);
	}

	UE::MTF::SetTimeoutScaleOverride(TOptional<double>());
	AssertEqual_Float(TEXT("Clearing the override restores the cmdline/settings fallback"), UE::MTF::GetEffectiveTimeoutScale(), Baseline);
}

bool URecycleOptInSuite::ShouldRecycleEnvBetweenTests_Implementation() const
{
	return true;
}

void USelfTest_EnvRecycleOverride::RunTest_Implementation(UModularTestSuite* Suite)
{
	// The override is process-global; the host may hold its own value, so the exit restores rather than clears.
	const TOptional<bool> SavedOverride = UE::MTF::GetEnvRecycleOverride();
	ON_SCOPE_EXIT{ UE::MTF::SetEnvRecycleOverride(SavedOverride); };

	UE::MTF::SetEnvRecycleOverride(TOptional<bool>());

	const UModularTestSuite* OptInSuite = GetDefault<URecycleOptInSuite>();
	const UModularTestSuite* DefaultSuite = GetDefault<UDefaultModularTestSuite>();
	const bool bDefaultBaseline = UE::MTF::IsEnvRecycleRequested(*DefaultSuite);

	AssertTrue(TEXT("The opt-in fixture suite requests recycle without an override"), UE::MTF::IsEnvRecycleRequested(*OptInSuite));

	UE::MTF::SetEnvRecycleOverride(false);
	AssertFalse(TEXT("An explicit false disables recycle even for an opt-in suite"), UE::MTF::IsEnvRecycleRequested(*OptInSuite));
	AssertFalse(TEXT("An explicit false disables recycle for a default suite"), UE::MTF::IsEnvRecycleRequested(*DefaultSuite));

	UE::MTF::SetEnvRecycleOverride(true);
	AssertTrue(TEXT("An explicit true enables recycle for a default suite"), UE::MTF::IsEnvRecycleRequested(*DefaultSuite));

	UE::MTF::SetEnvRecycleOverride(TOptional<bool>());
	AssertTrue(TEXT("Clearing the override restores the suite opt-in"), UE::MTF::IsEnvRecycleRequested(*OptInSuite));
	AssertTrue(TEXT("Clearing the override restores the default suite's fallback"), UE::MTF::IsEnvRecycleRequested(*DefaultSuite) == bDefaultBaseline);
}

void USelfTest_RunOverridesLifecycle::RunTest_Implementation(UModularTestSuite* Suite)
{
	// The overrides are process-global; the host may hold its own values, so the exit restores rather than clears.
	const TOptional<bool> SavedSuppressed = UE::MTF::GetTimeoutsSuppressedOverride();
	const TOptional<double> SavedScale = UE::MTF::GetTimeoutScaleOverride();
	const TOptional<bool> SavedRecycle = UE::MTF::GetEnvRecycleOverride();
	const bool bSavedApplied = UE::MTF::AreRunOverridesApplied();
	ON_SCOPE_EXIT
	{
		if (bSavedApplied && !UE::MTF::AreRunOverridesApplied())
		{
			// Re-apply first so the enclosing run's release still finds its flag set; the setters below restore the exact values.
			// Knobs only: the paired calls below nest inside the run's holds, so a full apply here would leak a hold past the run.
			UE::MTF::ApplyRunOverrideKnobs(FModularTestRunOverrides{ SavedSuppressed, SavedScale, SavedRecycle });
		}

		UE::MTF::SetTimeoutsSuppressedOverride(SavedSuppressed);
		UE::MTF::SetTimeoutScaleOverride(SavedScale);
		UE::MTF::SetEnvRecycleOverride(SavedRecycle);
	};

	UE::MTF::SetTimeoutsSuppressedOverride(TOptional<bool>());
	UE::MTF::SetTimeoutScaleOverride(TOptional<double>());
	UE::MTF::SetEnvRecycleOverride(TOptional<bool>());

	// The scale assertions pin the override values directly; the effective max would go vacuous under a cmdline scale that matches them.
	const double BaselineScale = UE::MTF::GetEffectiveTimeoutScale();

	FModularTestRunOverrides Overrides;
	Overrides.TimeoutScale = 4.0;
	Overrides.RecycleEnv = false;
	UE::MTF::ApplyRunOverrides(Overrides);

	AssertTrue(TEXT("Apply marks the run overrides applied"), UE::MTF::AreRunOverridesApplied());
	AssertTrue(TEXT("Apply pushes the carried scale"), UE::MTF::GetTimeoutScaleOverride().IsSet() && UE::MTF::GetTimeoutScaleOverride().GetValue() == 4.0);
	AssertTrue(TEXT("Apply pushes the carried recycle as an engaged false"), UE::MTF::GetEnvRecycleOverride().IsSet() && !UE::MTF::GetEnvRecycleOverride().GetValue());

	UE::MTF::ReleaseAppliedRunOverrides();
	AssertFalse(TEXT("Release clears the applied flag"), UE::MTF::AreRunOverridesApplied());
	AssertFalse(TEXT("Release restores the scale to unset"), UE::MTF::GetTimeoutScaleOverride().IsSet());
	AssertEqual_Float(TEXT("The released scale reads the baseline again"), static_cast<float>(UE::MTF::GetEffectiveTimeoutScale()), static_cast<float>(BaselineScale));

	// An all-unset set means the run carries no overrides, so a later release must not clear another owner's pushes.
	UE::MTF::SetTimeoutScaleOverride(2.0);
	UE::MTF::ApplyRunOverrides(FModularTestRunOverrides());
	AssertFalse(TEXT("An all-unset apply does not mark applied"), UE::MTF::AreRunOverridesApplied());

	UE::MTF::ReleaseAppliedRunOverrides();
	AssertTrue(TEXT("A release that never applied leaves foreign overrides standing"), UE::MTF::GetTimeoutScaleOverride().IsSet() && UE::MTF::GetTimeoutScaleOverride().GetValue() == 2.0);
	UE::MTF::SetTimeoutScaleOverride(TOptional<double>());

	// Suspension makes the scale irrelevant, so apply pushes it unset rather than as a stale value.
	Overrides.SuspendTimeouts = true;
	Overrides.TimeoutScale = 4.0;
	UE::MTF::ApplyRunOverrides(Overrides);
	AssertTrue(TEXT("Apply pushes suppression"), UE::MTF::AreTimeoutsSuppressed());
	AssertFalse(TEXT("Suppression applies the scale unset"), UE::MTF::GetTimeoutScaleOverride().IsSet());

	UE::MTF::ReleaseAppliedRunOverrides();
}

void USelfTest_TimeoutOverrideConfigGuidFold::RunTest_Implementation(UModularTestSuite* Suite)
{
	// The overrides are process-global; the host may hold its own values, so the exit restores rather than clears.
	const TOptional<bool> SavedSuppressed = UE::MTF::GetTimeoutsSuppressedOverride();
	const TOptional<double> SavedScale = UE::MTF::GetTimeoutScaleOverride();
	ON_SCOPE_EXIT
	{
		UE::MTF::SetTimeoutsSuppressedOverride(SavedSuppressed);
		UE::MTF::SetTimeoutScaleOverride(SavedScale);
	};

	// The fold reads the emitted state, which an attached debugger or a cmdline scale would vary; pin it to the default so the baseline is deterministic.
	UE::MTF::SetTimeoutsSuppressedOverride(false);
	UE::MTF::SetTimeoutScaleOverride(1.0);

	const FGuid SuiteGuid = FGuid::NewGuid();

	AssertTrue(TEXT("The default emitted state leaves the claim identity untouched"), UE::MTF::FoldTimeoutStateIntoConfigGuid(SuiteGuid) == SuiteGuid);

	UE::MTF::SetTimeoutScaleOverride(4.0);
	const FGuid ScaleFourGuid = UE::MTF::FoldTimeoutStateIntoConfigGuid(SuiteGuid);
	AssertTrue(TEXT("A non-default scale changes the claim identity"), ScaleFourGuid != SuiteGuid);
	AssertTrue(TEXT("The folded identity is deterministic for the same values"), UE::MTF::FoldTimeoutStateIntoConfigGuid(SuiteGuid) == ScaleFourGuid);

	UE::MTF::SetTimeoutScaleOverride(2.0);
	AssertTrue(TEXT("A different scale value produces a different claim identity"), UE::MTF::FoldTimeoutStateIntoConfigGuid(SuiteGuid) != ScaleFourGuid);

	UE::MTF::SetTimeoutScaleOverride(1.0);
	UE::MTF::SetTimeoutsSuppressedOverride(true);
	const FGuid SuppressedGuid = UE::MTF::FoldTimeoutStateIntoConfigGuid(SuiteGuid);
	AssertTrue(TEXT("Suppression changes the claim identity"), SuppressedGuid != SuiteGuid);

	// Suppression is emitted alone, so a scale change must not respawn suppressed workers.
	UE::MTF::SetTimeoutScaleOverride(4.0);
	AssertTrue(TEXT("The scale does not vary the identity while suppression is on"), UE::MTF::FoldTimeoutStateIntoConfigGuid(SuiteGuid) == SuppressedGuid);

	UE::MTF::SetTimeoutScaleOverride(1.0);
	UE::MTF::SetTimeoutsSuppressedOverride(false);
	AssertTrue(TEXT("Restoring the default emitted state restores the untouched identity"), UE::MTF::FoldTimeoutStateIntoConfigGuid(SuiteGuid) == SuiteGuid);
}

FString USelfTest_TagsMirroredAndPatternMatch::GetTags_Implementation() const
{
	return TEXT("[MTFSTags_A][MTFSTags_B]");
}

void USelfTest_TagsMirroredAndPatternMatch::RunTest_Implementation(UModularTestSuite* Suite)
{
	const FString ClassName = GetClass()->GetName();

	FAutomationTestFramework& Framework = FAutomationTestFramework::Get();

	auto ContainsSelf = [&ClassName](const TArray<FString>& Paths)
	{
		for (const FString& Path : Paths)
		{
			if (Path.Contains(ClassName))
			{
				return true;
			}
		}
		return false;
	};

	{
		TArray<FString> Matched;
		Framework.GetTestFullNamesMatchingTagPattern(Matched, TEXT("[MTFSTags_A]"));
		AssertTrue(TEXT("Mirror: [MTFSTags_A] matches this test"), ContainsSelf(Matched));
	}

	{
		TArray<FString> Matched;
		Framework.GetTestFullNamesMatchingTagPattern(Matched, TEXT("[MTFSTags_B]"));
		AssertTrue(TEXT("Mirror: [MTFSTags_B] matches this test"), ContainsSelf(Matched));
	}

	{
		TArray<FString> Matched;
		Framework.GetTestFullNamesMatchingTagPattern(Matched, TEXT("[MTFSTags_A] AND [MTFSTags_B]"));
		AssertTrue(TEXT("Pattern: AND of both registered tags matches"), ContainsSelf(Matched));
	}

	{
		TArray<FString> Matched;
		Framework.GetTestFullNamesMatchingTagPattern(Matched, TEXT("[MTFSTags_A] AND NOT [MTFSTags_B]"));
		AssertFalse(TEXT("Pattern: AND NOT excludes when both tags present"), ContainsSelf(Matched));
	}

	{
		TArray<FString> Matched;
		Framework.GetTestFullNamesMatchingTagPattern(Matched, TEXT("NOT [MTFSTags_Z]"));
		AssertTrue(TEXT("Pattern: NOT of an unregistered tag matches"), ContainsSelf(Matched));
	}
}

bool UOptOutSuite::ShouldRunByDefault_Implementation() const
{
	return false;
}

EMTFTestContext USelfTest_NoContextSuite::GetSupportedContexts_Implementation() const
{
	return EMTFTestContext::None;
}

TSubclassOf<UModularTestSuite> USelfTest_OptOutStub::GetTestSuite_Implementation() const
{
	return UOptOutSuite::StaticClass();
}

void USelfTest_SuiteRunByDefault::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	// Distinct StubName per stub so a substring filter targets one without matching the other.
	USelfTest_OptOutStub* OptOut = NewObject<USelfTest_OptOutStub>(GetTransientPackage());
	OptOut->StubName = TEXT("OptOutStub_SuiteRunByDefaultProbe");
	USelfTest_FilterStub* Plain = NewObject<USelfTest_FilterStub>(GetTransientPackage());
	Plain->StubName = TEXT("PlainStub_SuiteRunByDefaultProbe");

	auto Passes = [](const TUniquePtr<FModularTestFilter>& Filter, const UModularTest* Test)
	{
		const FString FullPath = Test->GetDisplayName().ToString();
		return Filter->PassesFilter({ Test, FullPath });
	};

	{
		const UOptOutSuite* OptOutCDO = GetDefault<UOptOutSuite>();
		const UDefaultModularTestSuite* DefaultCDO = GetDefault<UDefaultModularTestSuite>();
		AssertFalse(TEXT("UOptOutSuite returns false"), OptOutCDO->ShouldRunByDefault());
		AssertTrue(TEXT("UDefaultModularTestSuite returns true"), DefaultCDO->ShouldRunByDefault());
	}

	{
		TUniquePtr<FModularTestFilter> Filter = FModularTestRunParams::CreateNameFilter(FString(), true);
		AssertFalse(TEXT("RunAll excludes opt-out suite's test"), Passes(Filter, OptOut));
		AssertTrue(TEXT("RunAll includes default suite's test"), Passes(Filter, Plain));
	}

	{
		TUniquePtr<FModularTestFilter> Filter = FModularTestRunParams::CreateNameFilter(FString(), false);
		AssertFalse(TEXT("-Run=<plugin> with empty filter excludes opt-out suite's test"), Passes(Filter, OptOut));
		AssertTrue(TEXT("-Run=<plugin> with empty filter includes default suite's test"), Passes(Filter, Plain));
	}

	{
		TUniquePtr<FModularTestFilter> Filter = FModularTestRunParams::CreateNameFilter(Plain->GetDisplayName().ToString(), false);
		AssertTrue(TEXT("-Run=<plugin> -Filter=<name> includes a default suite's test that matches"), Passes(Filter, Plain));
		AssertFalse(TEXT("-Run=<plugin> -Filter=<name> still excludes opt-out test that does not match the filter"), Passes(Filter, OptOut));
	}

	{
		TUniquePtr<FModularTestFilter> Filter = FModularTestRunParams::CreateNameFilter(OptOut->GetDisplayName().ToString(), false);
		AssertTrue(TEXT("-Run=<plugin> -Filter=<opt-out name> force-includes the opt-out test"), Passes(Filter, OptOut));
	}
#endif
}

void USelfTest_TagFilterOptOutBypass::RunTest_Implementation(UModularTestSuite* Suite)
{
#if WITH_MODULAR_TEST_RUNNER
	USelfTest_OptOutStub* OptOut = NewObject<USelfTest_OptOutStub>(GetTransientPackage());
	OptOut->StubName = TEXT("OptOutStub_TagFilterBypassProbe");

	USelfTest_TestLevelOptOutStub* TestLevelOptOut = NewObject<USelfTest_TestLevelOptOutStub>(GetTransientPackage());

	auto Passes = [](const TUniquePtr<FModularTestFilter>& Filter, const UModularTest* Test, const bool bTagFilterMatched)
	{
		const FString FullPath = Test->GetDisplayName().ToString();
		return Filter->PassesFilter({ Test, FullPath, bTagFilterMatched });
	};

	{
		TUniquePtr<FModularTestFilter> Filter = FModularTestRunParams::CreateNameFilter(FString(), false);
		AssertTrue(TEXT("A positive tag match force-includes a suite-level opt-out test"), Passes(Filter, OptOut, true));
		AssertFalse(TEXT("Without a tag match the bare sweep still declines the suite-level opt-out"), Passes(Filter, OptOut, false));
		AssertTrue(TEXT("A positive tag match force-includes a test-level opt-out test"), Passes(Filter, TestLevelOptOut, true));
		AssertFalse(TEXT("Without a tag match the bare sweep still declines the test-level opt-out"), Passes(Filter, TestLevelOptOut, false));
	}

	{
		TUniquePtr<FModularTestFilter> Filter = FModularTestRunParams::CreateNameFilter(FString(), true);
		AssertTrue(TEXT("RunAll with a positive tag match includes the opt-out"), Passes(Filter, OptOut, true));
		AssertFalse(TEXT("RunAll without a tag match still declines the opt-out"), Passes(Filter, OptOut, false));
	}

	AssertTrue(TEXT("[X] selects on tags"), FModularTestRunner::IsPositiveTagFilterForTest(TEXT("[MTFSTagBypass_X]")));
	AssertTrue(TEXT("[X] AND NOT [Y] selects on tags"), FModularTestRunner::IsPositiveTagFilterForTest(TEXT("[MTFSTagBypass_X] AND NOT [MTFSTagBypass_Y]")));
	AssertFalse(TEXT("NOT [X] is exclusionary, not positive"), FModularTestRunner::IsPositiveTagFilterForTest(TEXT("NOT [MTFSTagBypass_X]")));
	AssertFalse(TEXT("An empty expression is not positive"), FModularTestRunner::IsPositiveTagFilterForTest(FString()));
#endif
}

TSubclassOf<UModularTestSuite> USelfTest_TaggedOptOutStub::GetTestSuite_Implementation() const
{
	return UOptOutSuite::StaticClass();
}

FString USelfTest_TaggedOptOutStub::GetTags_Implementation() const
{
	return TEXT("[MTFSelfForceRun]");
}

void USelfTest_TaggedOptOutStub::RunTest_Implementation(UModularTestSuite* Suite)
{
}

bool USelfTest_TestLevelOptOutStub::ShouldRunByDefault_Implementation() const
{
	return false;
}

void USelfTest_TestLevelOptOutStub::RunTest_Implementation(UModularTestSuite* Suite)
{
}

void UMTFLiveEventsCaptureSuite::SetupTestSuite_Implementation()
{
	CaptureHandle = FModularTestLiveEvents::Get().OnPhaseEvent.AddUObject(this, &UMTFLiveEventsCaptureSuite::HandlePhaseEvent);
}

void UMTFLiveEventsCaptureSuite::TeardownTestSuite_Implementation()
{
	FModularTestLiveEvents::Get().OnPhaseEvent.Remove(CaptureHandle);
	CaptureHandle.Reset();
}

void UMTFLiveEventsCaptureSuite::HandlePhaseEvent(const FModularTestPhaseEvent& Event)
{
	CapturedEvents.Add(Event);
}

TSubclassOf<UModularTestSuite> UMTFLiveEventsCapture_SeesOwnSetupComplete::GetTestSuite_Implementation() const
{
	return UMTFLiveEventsCaptureSuite::StaticClass();
}

void UMTFLiveEventsCapture_SeesOwnSetupComplete::RunTest_Implementation(UModularTestSuite* Suite)
{
	UMTFLiveEventsCaptureSuite* CaptureSuite = CastChecked<UMTFLiveEventsCaptureSuite>(Suite);
	const FString ExpectedSuiteName = CaptureSuite->GetDisplayName().ToString();

	const FModularTestPhaseEvent* SetupComplete = CaptureSuite->CapturedEvents.FindByPredicate(
		[&ExpectedSuiteName](const FModularTestPhaseEvent& Event)
		{
			return Event.Type == EModularTestPhaseEventType::PhaseCompleted
				&& Event.PhaseDisplayName == TEXT("SuiteSetup")
				&& Event.SuiteDisplayName == ExpectedSuiteName;
		});

	TEST_REQUIRE_TRUE(TEXT("Executor emitted a SuiteSetup completion for this suite"), SetupComplete != nullptr);
	TEST_ASSERT_TRUE(TEXT("A healthy setup reports Completed"), SetupComplete->Outcome == EModularTestPhaseOutcome::Completed);
	TEST_ASSERT_TRUE(TEXT("Setup duration is non-negative"), SetupComplete->DurationSeconds >= 0.0);

	// Routing keys are the executor's to stamp, not the suite's, so they need a real dispatch to assert against.
	TEST_ASSERT_EQUAL_STRING(TEXT("Setup event routes to this test's plugin"), SetupComplete->PluginName, GetPluginName());
	TEST_ASSERT_FALSE(TEXT("Setup event carries the bucket key"), SetupComplete->BucketKey.IsEmpty());
	TEST_ASSERT_TRUE(TEXT("Bucket key names this test's plugin"), SetupComplete->BucketKey.Contains(GetPluginName()));
}

#if WITH_MODULAR_TEST_RUNNER

static TOptional<FModularTestConfig> ParseTestConfigJsonForTest(const FString& Json, const FString& SourceLabel)
{
	TSharedPtr<FJsonValue> RootValue;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, RootValue) || !RootValue.IsValid())
	{
		return {};
	}

	FModularTestConfig Config;
	if (!FModularTestDiscovery::ParseTestConfigValueForTest(RootValue, SourceLabel, Config))
	{
		return {};
	}

	return Config;
}

static bool ParseEntriesArrayJsonForTest(const FString& Json, const FString& SourceLabel, FModularTestConfig& OutConfig)
{
	TSharedPtr<FJsonValue> RootValue;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);

	if (!FJsonSerializer::Deserialize(Reader, RootValue) || !RootValue.IsValid())
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* ArrayValues = nullptr;

	if (!RootValue->TryGetArray(ArrayValues) || !ArrayValues)
	{
		return false;
	}

	return FModularTestDiscovery::ParseEntriesArrayForTest(*ArrayValues, SourceLabel, OutConfig);
}

#endif

void USelfTest_ShimMirror_Spec::Define()
{
	Describe(TEXT("FinalizeForReporting"), [this]()
	{
		It(TEXT("mirrors emitted entries and scalars onto the shim"), [this]()
		{
			FMTFAutomationShim Shim(TEXT("MTFSelfTest_ShimMirror_Emit"), EAutomationTestFlags::None);

			FAutomationTestExecutionInfo Emitted;
			Emitted.bSuccessful = true;
			Emitted.Duration = 1.5;
			Emitted.AddEvent(FAutomationEvent(EAutomationEventType::Info, TEXT("Skipped: fixture reason")), 0, false);

			Shim.FinalizeForReporting(Emitted);

			const FAutomationTestExecutionInfo& Mirrored = Shim.GetExecutionInfoRef();
			TEST_ASSERT_TRUE(TEXT("bSuccessful mirrored"), Mirrored.bSuccessful);
			TEST_ASSERT_EQUAL_FLOAT(TEXT("Duration mirrored"), Mirrored.Duration, 1.5);
			TEST_ASSERT_EQUAL_INT(TEXT("Entry count mirrored"), Mirrored.GetEntries().Num(), 1);

			if (Mirrored.GetEntries().Num() == 1)
			{
				TEST_ASSERT_EQUAL_STRING(TEXT("Skip marker mirrored"), Mirrored.GetEntries()[0].Event.Message, TEXT("Skipped: fixture reason"));
			}
		});

		It(TEXT("replaces runtime entries instead of appending"), [this]()
		{
			FMTFAutomationShim Shim(TEXT("MTFSelfTest_ShimMirror_Replace"), EAutomationTestFlags::None);
			Shim.ReportInfo(TEXT("runtime entry recorded before finalize"));

			FAutomationTestExecutionInfo Emitted;
			Emitted.bSuccessful = false;
			Emitted.AddEvent(FAutomationEvent(EAutomationEventType::Info, TEXT("[Suite setup failure: Fixture] emitted rewrite")), 0, false);

			Shim.FinalizeForReporting(Emitted);

			const FAutomationTestExecutionInfo& Mirrored = Shim.GetExecutionInfoRef();
			TEST_ASSERT_EQUAL_INT(TEXT("Only the emitted entries remain"), Mirrored.GetEntries().Num(), 1);
			TEST_ASSERT_FALSE(TEXT("bSuccessful false mirrored"), Mirrored.bSuccessful);

			if (Mirrored.GetEntries().Num() == 1)
			{
				TEST_ASSERT_EQUAL_STRING(TEXT("Emitted entry replaced the runtime one"), Mirrored.GetEntries()[0].Event.Message, TEXT("[Suite setup failure: Fixture] emitted rewrite"));
			}
		});

		It(TEXT("preserves telemetry and analytics across the finalize rewrite"), [this]()
		{
			FMTFAutomationShim Shim(TEXT("MTFSelfTest_ShimMirror_Telemetry"), EAutomationTestFlags::None);
			Shim.AddTelemetryData(TEXT("FixturePoint"), 1.0, TEXT("FixtureContext"));
			Shim.AddAnalyticsItem(TEXT("FixtureAnalytics"));

			FAutomationTestExecutionInfo Emitted;
			Emitted.bSuccessful = true;

			Shim.FinalizeForReporting(Emitted);

			const FAutomationTestExecutionInfo& Mirrored = Shim.GetExecutionInfoRef();
			TEST_ASSERT_EQUAL_INT(TEXT("Telemetry preserved"), Mirrored.TelemetryItems.Num(), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("Analytics preserved"), Mirrored.AnalyticsItems.Num(), 1);
		});

		It(TEXT("scalar finalize preserves runtime entries for the cancel path"), [this]()
		{
			FMTFAutomationShim Shim(TEXT("MTFSelfTest_ShimMirror_Cancel"), EAutomationTestFlags::None);
			Shim.ReportInfo(TEXT("runtime entry survives cancel"));

			Shim.FinalizeForReporting(false, 0.25);

			const FAutomationTestExecutionInfo& Mirrored = Shim.GetExecutionInfoRef();
			TEST_ASSERT_EQUAL_INT(TEXT("Runtime entry preserved"), Mirrored.GetEntries().Num(), 1);
			TEST_ASSERT_FALSE(TEXT("bSuccessful set by scalar finalize"), Mirrored.bSuccessful);
		});
	});
}

void USelfTest_TestConfig_Spec::Define()
{
#if WITH_MODULAR_TEST_RUNNER
	Describe(TEXT("Parser"), [this]()
	{
		It(TEXT("parses array form with multiple entries"), [this]()
		{
			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "FooTests" },
					{ "TestPlugin": "BarTests", "Suites": ["UBarSuite"], "TagFilter": "[Smoke]" }
				]
			)json");

			TSharedPtr<FJsonValue> RootValue;
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
			const bool bParsed = FJsonSerializer::Deserialize(Reader, RootValue);
			TEST_ASSERT_TRUE(TEXT("Fixture JSON parses"), bParsed && RootValue.IsValid());

			const TArray<TSharedPtr<FJsonValue>>* ArrayValues = nullptr;
			const bool bIsArray = RootValue->TryGetArray(ArrayValues) && ArrayValues != nullptr;
			TEST_ASSERT_TRUE(TEXT("Fixture is an array"), bIsArray);
			if (!bIsArray)
			{
				return;
			}

			FModularTestConfig Config;
			const bool bOk = FModularTestDiscovery::ParseEntriesArrayForTest(*ArrayValues, TEXT("fixture://array"), Config);
			TEST_ASSERT_TRUE(TEXT("ParseEntriesArray returns true on valid input"), bOk);
			TEST_ASSERT_EQUAL_INT(TEXT("Two entries parsed"), Config.Entries.Num(), 2);

			if (Config.Entries.Num() >= 2)
			{
				TEST_ASSERT_EQUAL_STRING(TEXT("Entry 0 TestPlugin"), Config.Entries[0].TestPlugin.ToString(), TEXT("FooTests"));
				TEST_ASSERT_TRUE(TEXT("Entry 0 has no Suites"), Config.Entries[0].Suites.Num() == 0);
				TEST_ASSERT_TRUE(TEXT("Entry 0 has empty TagFilter"), Config.Entries[0].TagFilter.IsEmpty());

				TEST_ASSERT_EQUAL_STRING(TEXT("Entry 1 TestPlugin"), Config.Entries[1].TestPlugin.ToString(), TEXT("BarTests"));
				TEST_ASSERT_EQUAL_INT(TEXT("Entry 1 has one Suite"), Config.Entries[1].Suites.Num(), 1);
				if (Config.Entries[1].Suites.Num() == 1)
				{
					TEST_ASSERT_EQUAL_STRING(TEXT("Entry 1 Suite name"), Config.Entries[1].Suites[0], TEXT("UBarSuite"));
				}
				TEST_ASSERT_EQUAL_STRING(TEXT("Entry 1 TagFilter"), Config.Entries[1].TagFilter, TEXT("[Smoke]"));
			}

			TEST_ASSERT_EQUAL_STRING(TEXT("SourceLabel propagated"), Config.SourceLabel, TEXT("fixture://array"));
		});

		It(TEXT("flattens Then children pre-order with DependsOnCompanion set"), [this]()
		{
			const FString Json = TEXT(R"json(
				[
					{
						"TestPlugin": "SmokeTests",
						"Suites": ["USmokeSuite"],
						"TagFilter": "[Smoke]",
						"Then":
						[
							{ "TestPlugin": "HeavyTests" }
						]
					}
				]
			)json");

			TOptional<FModularTestConfig> Config = ParseTestConfigJsonForTest(Json, TEXT("fixture://then-flatten"));
			TEST_ASSERT_TRUE(TEXT("Then JSON parses"), Config.IsSet());
			if (!Config.IsSet())
			{
				return;
			}

			TEST_ASSERT_EQUAL_INT(TEXT("Prereq and dependent both flattened"), Config->Entries.Num(), 2);
			if (Config->Entries.Num() < 2)
			{
				return;
			}

			TEST_ASSERT_EQUAL_STRING(TEXT("Entry 0 is the prereq (pre-order)"), Config->Entries[0].TestPlugin.ToString(), TEXT("SmokeTests"));
			TEST_ASSERT_TRUE(TEXT("Prereq has no DependsOnCompanion"), Config->Entries[0].DependsOnCompanion.IsEmpty());

			TEST_ASSERT_EQUAL_STRING(TEXT("Entry 1 is the dependent"), Config->Entries[1].TestPlugin.ToString(), TEXT("HeavyTests"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Dependent depends on the prereq companion"), Config->Entries[1].DependsOnCompanion.ToString(), TEXT("SmokeTests"));
		});

		It(TEXT("rejects a Then child that duplicates another entry's TestPlugin"), [this]()
		{
			AddExpectedError(TEXT("which cannot be sliced"), -1);

			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "BarTests" },
					{ "TestPlugin": "FooTests", "Then": [ { "TestPlugin": "BarTests" } ] }
				]
			)json");

			TOptional<FModularTestConfig> Config = ParseTestConfigJsonForTest(Json, TEXT("fixture://then-dup"));
			TEST_ASSERT_FALSE(TEXT("Cross-branch duplicate rejected"), Config.IsSet());
		});

		It(TEXT("rejects a Then cycle"), [this]()
		{
			AddExpectedError(TEXT("forms a cycle"), -1);

			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "LoopTests", "Then": [ { "TestPlugin": "LoopTests" } ] }
				]
			)json");

			TOptional<FModularTestConfig> Config = ParseTestConfigJsonForTest(Json, TEXT("fixture://then-cycle"));
			TEST_ASSERT_FALSE(TEXT("Cycle rejected"), Config.IsSet());
		});

		It(TEXT("keeps three sibling slices of one companion in declaration order"), [this]()
		{
			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "FooTests", "Suites": ["UFirstSuite"] },
					{ "TestPlugin": "FooTests", "TagFilter": "[Smoke]" },
					{ "TestPlugin": "FooTests", "Suites": ["UThirdSuite"], "TagFilter": "[Nightly]" }
				]
			)json");

			FModularTestConfig Config;

			TEST_REQUIRE_TRUE(TEXT("Three slices of one companion parse"), ParseEntriesArrayJsonForTest(Json, TEXT("fixture://three-slices"), Config));
			TEST_REQUIRE_EQUAL_INT(TEXT("All three slices survive"), Config.Entries.Num(), 3);
			TEST_ASSERT_EQUAL_INT(TEXT("All three name the one companion"), Config.FindMatchingEntries(FModularTestUnresolvedPluginRef(TEXT("FooTests"))).Num(), 3);

			TEST_REQUIRE_EQUAL_INT(TEXT("The first slice kept its one suite"), Config.Entries[0].Suites.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("Declaration order puts the suite-only slice first"), Config.Entries[0].Suites[0], TEXT("UFirstSuite"));
			TEST_ASSERT_TRUE(TEXT("The first slice carries no tag filter"), Config.Entries[0].TagFilter.IsEmpty());

			TEST_ASSERT_TRUE(TEXT("The tag-only slice names no suite"), Config.Entries[1].Suites.IsEmpty());
			TEST_ASSERT_EQUAL_STRING(TEXT("And it is the second slice"), Config.Entries[1].TagFilter, TEXT("[Smoke]"));

			TEST_REQUIRE_EQUAL_INT(TEXT("The third slice kept its one suite"), Config.Entries[2].Suites.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The third slice keeps its own suite"), Config.Entries[2].Suites[0], TEXT("UThirdSuite"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The third slice keeps its own tag filter"), Config.Entries[2].TagFilter, TEXT("[Nightly]"));
		});

		It(TEXT("FindMatchingEntries lists only the matching slices, in declaration order"), [this]()
		{
			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "FooTests", "TagFilter": "[First]" },
					{ "TestPlugin": "BarTests", "TagFilter": "[Bar]" },
					{ "TestPlugin": "FooTests", "TagFilter": "[Second]" }
				]
			)json");

			FModularTestConfig Config;

			TEST_REQUIRE_TRUE(TEXT("Interleaved slices parse"), ParseEntriesArrayJsonForTest(Json, TEXT("fixture://interleaved-slices"), Config));

			const TArray<const FModularTestConfigEntry*> FooMatches = Config.FindMatchingEntries(FModularTestUnresolvedPluginRef(TEXT("FooTests")));

			TEST_REQUIRE_EQUAL_INT(TEXT("Only the two FooTests slices match"), FooMatches.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("The slice declared first is listed first"), FooMatches[0]->TagFilter, TEXT("[First]"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The slice declared past BarTests is listed second"), FooMatches[1]->TagFilter, TEXT("[Second]"));

			const TArray<const FModularTestConfigEntry*> BarMatches = Config.FindMatchingEntries(FModularTestUnresolvedPluginRef(TEXT("BarTests")));

			TEST_REQUIRE_EQUAL_INT(TEXT("The companion named once matches only itself"), BarMatches.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("And carries its own tag filter"), BarMatches[0]->TagFilter, TEXT("[Bar]"));

			TEST_ASSERT_EQUAL_INT(TEXT("A ref no entry names matches nothing"), Config.FindMatchingEntries(FModularTestUnresolvedPluginRef(TEXT("BazTests"))).Num(), 0);
		});

		It(TEXT("FindMatchingEntry still answers with the first of several slices"), [this]()
		{
			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "FooTests", "TagFilter": "[First]" },
					{ "TestPlugin": "FooTests", "TagFilter": "[Second]" }
				]
			)json");

			FModularTestConfig Config;

			TEST_REQUIRE_TRUE(TEXT("Two slices parse"), ParseEntriesArrayJsonForTest(Json, TEXT("fixture://first-of-several"), Config));

			const FModularTestConfigEntry* FirstMatch = Config.FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("FooTests")));
			const TArray<const FModularTestConfigEntry*> AllMatches = Config.FindMatchingEntries(FModularTestUnresolvedPluginRef(TEXT("FooTests")));

			TEST_REQUIRE_TRUE(TEXT("The singular lookup still answers"), FirstMatch != nullptr);
			TEST_REQUIRE_EQUAL_INT(TEXT("There really are several to choose between"), AllMatches.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("It answers with the slice declared first"), FirstMatch->TagFilter, TEXT("[First]"));
			TEST_ASSERT_TRUE(TEXT("And that is the entry the plural lookup lists first"), FirstMatch == AllMatches[0]);
		});

		It(TEXT("keeps an unscoped slice beside a scoped slice of the same companion"), [this]()
		{
			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "FooTests" },
					{ "TestPlugin": "FooTests", "Suites": ["UScopedSuite"], "TagFilter": "[Smoke]" }
				]
			)json");

			FModularTestConfig Config;

			TEST_REQUIRE_TRUE(TEXT("The pair parses"), ParseEntriesArrayJsonForTest(Json, TEXT("fixture://open-and-scoped"), Config));

			const TArray<const FModularTestConfigEntry*> Matches = Config.FindMatchingEntries(FModularTestUnresolvedPluginRef(TEXT("FooTests")));

			TEST_REQUIRE_EQUAL_INT(TEXT("Both slices are kept"), Matches.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("The unscoped slice names no suite"), Matches[0]->Suites.IsEmpty());
			TEST_ASSERT_TRUE(TEXT("The unscoped slice carries no tag filter"), Matches[0]->TagFilter.IsEmpty());

			TEST_REQUIRE_EQUAL_INT(TEXT("The scoped slice kept its one suite"), Matches[1]->Suites.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The scoped slice keeps its own suite"), Matches[1]->Suites[0], TEXT("UScopedSuite"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The scoped slice keeps its own tag filter"), Matches[1]->TagFilter, TEXT("[Smoke]"));
		});

		It(TEXT("keeps two slices that differ only by the suites they name"), [this]()
		{
			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "FooTests", "Suites": ["UFirstSuite"] },
					{ "TestPlugin": "FooTests", "Suites": ["USecondSuite"] }
				]
			)json");

			FModularTestConfig Config;

			TEST_REQUIRE_TRUE(TEXT("Slices differing only by Suites parse"), ParseEntriesArrayJsonForTest(Json, TEXT("fixture://suite-slices"), Config));

			const TArray<const FModularTestConfigEntry*> Matches = Config.FindMatchingEntries(FModularTestUnresolvedPluginRef(TEXT("FooTests")));

			TEST_REQUIRE_EQUAL_INT(TEXT("Both slices are kept"), Matches.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("The first slice admits the suite it named"), FModularTestRunner::DoesEntryAllowSuite(*Matches[0], TEXT("UFirstSuite")));
			TEST_ASSERT_FALSE(TEXT("The first slice does not inherit the second's suite"), FModularTestRunner::DoesEntryAllowSuite(*Matches[0], TEXT("USecondSuite")));
			TEST_ASSERT_TRUE(TEXT("The second slice admits the suite it named"), FModularTestRunner::DoesEntryAllowSuite(*Matches[1], TEXT("USecondSuite")));
			TEST_ASSERT_FALSE(TEXT("The second slice does not inherit the first's suite"), FModularTestRunner::DoesEntryAllowSuite(*Matches[1], TEXT("UFirstSuite")));
		});

		It(TEXT("rejects the whole descriptor when a Then child names a sliced companion"), [this]()
		{
			AddExpectedError(TEXT("which cannot be sliced"), -1);

			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "BarTests", "TagFilter": "[Fast]" },
					{ "TestPlugin": "BarTests", "TagFilter": "[Slow]" },
					{ "TestPlugin": "FooTests", "Then": [ { "TestPlugin": "BarTests" } ] }
				]
			)json");

			FModularTestConfig Config;

			TEST_ASSERT_FALSE(TEXT("A prerequisite that is also sliced is rejected"), ParseEntriesArrayJsonForTest(Json, TEXT("fixture://sliced-prereq"), Config));
			TEST_ASSERT_EQUAL_INT(TEXT("The slices that had already parsed go with it"), Config.Entries.Num(), 0);
		});

		It(TEXT("still rejects a Then cycle declared beside sibling slices"), [this]()
		{
			AddExpectedError(TEXT("forms a cycle"), -1);

			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "FooTests", "TagFilter": "[Fast]" },
					{ "TestPlugin": "FooTests", "TagFilter": "[Slow]" },
					{ "TestPlugin": "LoopTests", "Then": [ { "TestPlugin": "LoopTests" } ] }
				]
			)json");

			FModularTestConfig Config;

			TEST_ASSERT_FALSE(TEXT("The cycle is still rejected"), ParseEntriesArrayJsonForTest(Json, TEXT("fixture://slices-and-cycle"), Config));
			TEST_ASSERT_EQUAL_INT(TEXT("Entries are reset on rejection"), Config.Entries.Num(), 0);
		});

		It(TEXT("still rejects the whole descriptor when one of two slices has an unknown field"), [this]()
		{
			AddExpectedError(TEXT("has unknown field"), -1);

			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "FooTests", "Suites": ["UFirstSuite"] },
					{ "TestPlugin": "FooTests", "Suite": "USecondSuite" }
				]
			)json");

			FModularTestConfig Config;

			TEST_ASSERT_FALSE(TEXT("The unknown field still rejects the descriptor"), ParseEntriesArrayJsonForTest(Json, TEXT("fixture://slice-unknown-field"), Config));
			TEST_ASSERT_EQUAL_INT(TEXT("The slice that parsed cleanly goes with it"), Config.Entries.Num(), 0);
		});

		It(TEXT("keeps four slices of one companion that differ only by tag filter"), [this]()
		{
			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "FooTests", "TagFilter": "[Fast]" },
					{ "TestPlugin": "FooTests", "TagFilter": "[!JIP]" },
					{ "TestPlugin": "FooTests", "TagFilter": "[Fast][!JIP]" },
					{ "TestPlugin": "FooTests", "TagFilter": "[Nightly]" }
				]
			)json");

			FModularTestConfig Config;

			TEST_REQUIRE_TRUE(TEXT("Four overlapping tag slices parse"), ParseEntriesArrayJsonForTest(Json, TEXT("fixture://four-tag-slices"), Config));
			TEST_ASSERT_EQUAL_INT(TEXT("All four survive as distinct entries"), Config.Entries.Num(), 4);
			TEST_ASSERT_EQUAL_INT(TEXT("All four match the one companion"), Config.FindMatchingEntries(FModularTestUnresolvedPluginRef(TEXT("FooTests"))).Num(), 4);
			TEST_ASSERT_EQUAL_STRING(TEXT("Declaration order is preserved across all four"), Config.Entries[2].TagFilter, TEXT("[Fast][!JIP]"));
		});

		It(TEXT("keeps slices of two different companions independent of each other"), [this]()
		{
			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "FooTests", "TagFilter": "[Fast]" },
					{ "TestPlugin": "BarTests", "Suites": ["UBarSuite"] },
					{ "TestPlugin": "FooTests", "TagFilter": "[!JIP]" },
					{ "TestPlugin": "BarTests", "TagFilter": "[Smoke]" }
				]
			)json");

			FModularTestConfig Config;

			TEST_REQUIRE_TRUE(TEXT("Interleaved slices of two companions parse"), ParseEntriesArrayJsonForTest(Json, TEXT("fixture://two-companion-slices"), Config));
			TEST_ASSERT_EQUAL_INT(TEXT("Every entry survives"), Config.Entries.Num(), 4);
			TEST_ASSERT_EQUAL_INT(TEXT("Foo matches only its own two slices"), Config.FindMatchingEntries(FModularTestUnresolvedPluginRef(TEXT("FooTests"))).Num(), 2);
			TEST_ASSERT_EQUAL_INT(TEXT("Bar matches only its own two slices"), Config.FindMatchingEntries(FModularTestUnresolvedPluginRef(TEXT("BarTests"))).Num(), 2);
			TEST_ASSERT_EQUAL_INT(TEXT("A companion named by no entry matches nothing"), Config.FindMatchingEntries(FModularTestUnresolvedPluginRef(TEXT("BazTests"))).Num(), 0);
		});

		It(TEXT("keeps a slice that repeats an identical earlier slice"), [this]()
		{
			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "FooTests", "TagFilter": "[Fast]" },
					{ "TestPlugin": "FooTests", "TagFilter": "[Fast]" }
				]
			)json");

			FModularTestConfig Config;

			TEST_REQUIRE_TRUE(TEXT("An exact duplicate slice still parses"), ParseEntriesArrayJsonForTest(Json, TEXT("fixture://identical-slices"), Config));
			TEST_ASSERT_EQUAL_INT(TEXT("Both entries are kept rather than deduplicated at parse time"), Config.Entries.Num(), 2);
		});

		It(TEXT("rejects a sliced companion on either end of a Then edge"), [this]()
		{
			// Exact count, so a rejection that stops logging or takes a different path fails the test.
			AddExpectedError(TEXT("cannot be sliced"), 2);

			const FString PrerequisiteSliced = TEXT(R"json(
				[
					{ "TestPlugin": "FooTests", "TagFilter": "[Fast]" },
					{ "TestPlugin": "FooTests", "Then": [ { "TestPlugin": "BarTests" } ] }
				]
			)json");

			FModularTestConfig PrerequisiteConfig;
			TEST_ASSERT_FALSE(TEXT("A sliced prerequisite rejects the descriptor"), ParseEntriesArrayJsonForTest(PrerequisiteSliced, TEXT("fixture://sliced-prereq"), PrerequisiteConfig));

			const FString DependentSliced = TEXT(R"json(
				[
					{ "TestPlugin": "FooTests", "Then": [ { "TestPlugin": "BarTests" } ] },
					{ "TestPlugin": "BarTests", "TagFilter": "[Fast]" }
				]
			)json");

			FModularTestConfig DependentConfig;
			TEST_ASSERT_FALSE(TEXT("A sliced dependent rejects the descriptor too"), ParseEntriesArrayJsonForTest(DependentSliced, TEXT("fixture://sliced-dependent"), DependentConfig));
		});

		It(TEXT("rejects a sliced Then companion regardless of which entry is declared first"), [this]()
		{
			AddExpectedError(TEXT("cannot be sliced"), 1);

			const FString SliceFirst = TEXT(R"json(
				[
					{ "TestPlugin": "BarTests", "TagFilter": "[Fast]" },
					{ "TestPlugin": "FooTests", "Then": [ { "TestPlugin": "BarTests" } ] }
				]
			)json");

			FModularTestConfig SliceFirstConfig;

			// Order independence is what stops a Then duplicate banding a dependent ahead of its own prerequisite.
			TEST_ASSERT_FALSE(TEXT("The slice declared before the Then still rejects"), ParseEntriesArrayJsonForTest(SliceFirst, TEXT("fixture://slice-before-then"), SliceFirstConfig));
		});

		It(TEXT("parses object shorthand to a single entry"), [this]()
		{
			const FString Json = TEXT(R"json({ "TestPlugin": "FooTests" })json");
			TOptional<FModularTestConfig> Config = ParseTestConfigJsonForTest(Json, TEXT("fixture://obj-shorthand"));

			TEST_ASSERT_TRUE(TEXT("Object shorthand parses"), Config.IsSet());
			if (Config.IsSet())
			{
				TEST_ASSERT_EQUAL_INT(TEXT("Single entry produced"), Config->Entries.Num(), 1);
				if (Config->Entries.Num() == 1)
				{
					TEST_ASSERT_EQUAL_STRING(TEXT("Entry TestPlugin"), Config->Entries[0].TestPlugin.ToString(), TEXT("FooTests"));
					TEST_ASSERT_TRUE(TEXT("Empty Suites"), Config->Entries[0].Suites.Num() == 0);
					TEST_ASSERT_TRUE(TEXT("Empty TagFilter"), Config->Entries[0].TagFilter.IsEmpty());
				}
			}
		});

		It(TEXT("rejects bare string TestConfig"), [this]()
		{
			AddExpectedError(TEXT("TestConfig must be an object"), -1);

			TOptional<FModularTestConfig> Config = ParseTestConfigJsonForTest(TEXT("\"foo\""), TEXT("fixture://reject-string"));
			TEST_ASSERT_FALSE(TEXT("String value rejected"), Config.IsSet());
		});

		It(TEXT("rejects entry with unknown field"), [this]()
		{
			AddExpectedError(TEXT("has unknown field"), -1);

			const FString Json = TEXT(R"json([{ "TestPlugin": "X", "Suite": "Y" }])json");
			TOptional<FModularTestConfig> Config = ParseTestConfigJsonForTest(Json, TEXT("fixture://reject-unknown"));
			TEST_ASSERT_FALSE(TEXT("Unknown-field entry rejected, no valid entries"), Config.IsSet());
		});

		It(TEXT("rejects entry missing TestPlugin"), [this]()
		{
			AddExpectedError(TEXT("missing required field \"TestPlugin\""), -1);

			const FString Json = TEXT(R"json([{ "Suites": ["UFoo"] }])json");
			TOptional<FModularTestConfig> Config = ParseTestConfigJsonForTest(Json, TEXT("fixture://missing-tp"));
			TEST_ASSERT_FALSE(TEXT("Missing-TestPlugin entry rejected, no valid entries"), Config.IsSet());
		});

		It(TEXT("rejects entry with non-string TagFilter"), [this]()
		{
			AddExpectedError(TEXT("TagFilter must be a string expression"), -1);

			const FString Json = TEXT(R"json([{ "TestPlugin": "X", "TagFilter": ["[Smoke]"] }])json");
			TOptional<FModularTestConfig> Config = ParseTestConfigJsonForTest(Json, TEXT("fixture://tf-array"));
			TEST_ASSERT_FALSE(TEXT("TagFilter-array entry rejected, no valid entries"), Config.IsSet());
		});

		It(TEXT("standalone file rejects object shorthand"), [this]()
		{
			AddExpectedError(TEXT("standalone .testconfig.json must be a JSON array"), -1);

			const FString TempPath = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("MTF_FileFormObjectReject.testconfig.json"));
			const FString ObjectJson = TEXT(R"json({ "TestPlugin": "X" })json");
			const bool bWritten = FFileHelper::SaveStringToFile(ObjectJson, *TempPath);
			TEST_ASSERT_TRUE(TEXT("Fixture file written"), bWritten);

			TOptional<FModularTestConfig> Config = FModularTestDiscovery::LoadTestConfigFromFile(TempPath);
			TEST_ASSERT_FALSE(TEXT("Object-form file rejected"), Config.IsSet());

			IFileManager::Get().Delete(*TempPath);
		});

		It(TEXT("LoadTestConfigFromFile returns empty on missing file"), [this]()
		{
			AddExpectedError(TEXT("could not be opened"), 1);

			const FString MissingPath = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("MTF_NonexistentFixture.testconfig.json"));
			IFileManager::Get().Delete(*MissingPath);

			TOptional<FModularTestConfig> Config = FModularTestDiscovery::LoadTestConfigFromFile(MissingPath);
			TEST_ASSERT_FALSE(TEXT("Missing file returns empty optional"), Config.IsSet());
		});

		It(TEXT("LoadTestConfigFromFile returns empty on malformed JSON"), [this]()
		{
			AddExpectedError(TEXT("JSON parse failed"), 1);

			const FString TempPath = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("MTF_MalformedFixture.testconfig.json"));
			const FString MalformedJson = TEXT("{ this is not valid json");
			const bool bWritten = FFileHelper::SaveStringToFile(MalformedJson, *TempPath);
			TEST_ASSERT_TRUE(TEXT("Fixture file written"), bWritten);

			TOptional<FModularTestConfig> Config = FModularTestDiscovery::LoadTestConfigFromFile(TempPath);
			TEST_ASSERT_FALSE(TEXT("Malformed JSON returns empty optional"), Config.IsSet());

			IFileManager::Get().Delete(*TempPath);
		});

		It(TEXT("parsed JSON drives DoesEntryAllowSuite per-entry"), [this]()
		{
			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "CompA", "Suites": ["UFooSuite"] },
					{ "TestPlugin": "CompB", "Suites": ["UBarSuite"] }
				]
			)json");

			TOptional<FModularTestConfig> Config = ParseTestConfigJsonForTest(Json, TEXT("fixture://json-driven-suite"));
			TEST_ASSERT_TRUE(TEXT("Multi-entry JSON parses"), Config.IsSet());
			if (!Config.IsSet())
			{
				return;
			}

			TEST_ASSERT_EQUAL_INT(TEXT("Two entries parsed"), Config->Entries.Num(), 2);
			if (Config->Entries.Num() != 2)
			{
				return;
			}

			TEST_ASSERT_TRUE(TEXT("Entry 0 (CompA) allows UFooSuite"), FModularTestRunner::DoesEntryAllowSuite(Config->Entries[0], TEXT("UFooSuite")));
			TEST_ASSERT_FALSE(TEXT("Entry 0 (CompA) does NOT allow UBarSuite"), FModularTestRunner::DoesEntryAllowSuite(Config->Entries[0], TEXT("UBarSuite")));

			TEST_ASSERT_TRUE(TEXT("Entry 1 (CompB) allows UBarSuite"), FModularTestRunner::DoesEntryAllowSuite(Config->Entries[1], TEXT("UBarSuite")));
			TEST_ASSERT_FALSE(TEXT("Entry 1 (CompB) does NOT allow UFooSuite"), FModularTestRunner::DoesEntryAllowSuite(Config->Entries[1], TEXT("UFooSuite")));
		});
	});

	Describe(TEXT("Registry"), [this]()
	{
		AfterEach([this]()
		{
			FModularTestConfigRegistry::Get().Invalidate();
		});

		It(TEXT("finds config by parent plugin name"), [this]()
		{
			FModularTestConfigRegistry& Registry = FModularTestConfigRegistry::Get();
			Registry.EnsureBuilt();

			const FModularTestConfig* Config = Registry.FindByParentPlugin(TEXT("ModularTestFramework"));
			TEST_ASSERT_TRUE(TEXT("Found by parent name"), Config != nullptr);
			if (Config)
			{
				TEST_ASSERT_TRUE(TEXT("At least one entry"), Config->Entries.Num() > 0);
				if (Config->Entries.Num() > 0)
				{
					TEST_ASSERT_EQUAL_STRING(TEXT("First entry TestPlugin"), Config->Entries[0].TestPlugin.ToString(), TEXT("ModularTestFrameworkTests"));
				}
			}
		});

		It(TEXT("standalone .testconfig.json parses to a TestPlugin list"), [this]()
		{
			const FString TempPath = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("MTF_FileFormExpansion.testconfig.json"));
			const FString ArrayJson = TEXT(R"json([{ "TestPlugin": "ModularTestFrameworkTests" }])json");
			const bool bWritten = FFileHelper::SaveStringToFile(ArrayJson, *TempPath);
			TEST_ASSERT_TRUE(TEXT("Fixture file written"), bWritten);

			TOptional<FModularTestConfig> FileConfig = FModularTestDiscovery::LoadTestConfigFromFile(TempPath);
			TEST_ASSERT_TRUE(TEXT("LoadTestConfigFromFile succeeds"), FileConfig.IsSet());

			if (FileConfig.IsSet())
			{
				TEST_ASSERT_EQUAL_INT(TEXT("Expected one entry"), FileConfig->Entries.Num(), 1);
				if (FileConfig->Entries.Num() == 1)
				{
					TEST_ASSERT_EQUAL_STRING(TEXT("Entry TestPlugin matches"), FileConfig->Entries[0].TestPlugin.ToString(), TEXT("ModularTestFrameworkTests"));
				}
			}

			IFileManager::Get().Delete(*TempPath);
		});

		It(TEXT("invalidate then rebuild yields same parent count"), [this]()
		{
			FModularTestConfigRegistry& Registry = FModularTestConfigRegistry::Get();
			Registry.EnsureBuilt();
			const int32 BeforeCount = Registry.AllByParent().Num();
			TEST_ASSERT_TRUE(TEXT("Built registry has entries"), BeforeCount > 0);

			Registry.Invalidate();
			Registry.EnsureBuilt();
			const int32 AfterCount = Registry.AllByParent().Num();
			TEST_ASSERT_EQUAL_INT(TEXT("Rebuilt count matches"), AfterCount, BeforeCount);
		});

		It(TEXT("AddDiscoveredTest rejects empty TestCompanion"), [this]()
		{
			AddExpectedError(TEXT("empty TestCompanion"), 1);

			const FString FakeParent = TEXT("MTF_SelfTest_FakeParentDoesNotExist");
			FModularTestRegistry::Get().AddDiscoveredTest(FakeParent, FString(), USelfTest_BasicAssertions::StaticClass());

			const FModularTestRegistration* Reg = FModularTestRegistry::Get().FindRegistration(FakeParent);
			TEST_ASSERT_TRUE(TEXT("No registration created with empty companion"), Reg == nullptr);
		});
	});

	Describe(TEXT("Suite narrowing"), [this]()
	{
		It(TEXT("allows declared suite and rejects undeclared"), [this]()
		{
			FModularTestConfigEntry NarrowToA;
			NarrowToA.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("ModularTestFrameworkTests"));
			NarrowToA.Suites = { TEXT("UFooSuite") };

			const bool bAllowsA = FModularTestRunner::DoesEntryAllowSuite(NarrowToA, TEXT("UFooSuite"));
			const bool bAllowsB = FModularTestRunner::DoesEntryAllowSuite(NarrowToA, TEXT("UBarSuite"));

			TEST_ASSERT_TRUE(TEXT("Narrow entry allows its declared suite"), bAllowsA);
			TEST_ASSERT_FALSE(TEXT("Narrow entry rejects undeclared suite"), bAllowsB);
		});

		It(TEXT("empty Suites allows every bucket"), [this]()
		{
			FModularTestConfigEntry NoNarrow;
			NoNarrow.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("ModularTestFrameworkTests"));

			const bool bAllowsAUnconstrained = FModularTestRunner::DoesEntryAllowSuite(NoNarrow, TEXT("UFooSuite"));
			const bool bAllowsBUnconstrained = FModularTestRunner::DoesEntryAllowSuite(NoNarrow, TEXT("UBarSuite"));

			TEST_ASSERT_TRUE(TEXT("Unconstrained entry allows suite A"), bAllowsAUnconstrained);
			TEST_ASSERT_TRUE(TEXT("Unconstrained entry allows suite B"), bAllowsBUnconstrained);
		});

		It(TEXT("tolerates U-prefix mismatch on either side"), [this]()
		{
			FModularTestConfigEntry PrefixForm;
			PrefixForm.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("ModularTestFrameworkTests"));
			PrefixForm.Suites = { TEXT("FooSuite") };

			const bool bAllowsAWithoutPrefix = FModularTestRunner::DoesEntryAllowSuite(PrefixForm, TEXT("UFooSuite"));
			TEST_ASSERT_TRUE(TEXT("U-prefix tolerated"), bAllowsAWithoutPrefix);

			FModularTestConfigEntry UPrefixedEntry;
			UPrefixedEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("ModularTestFrameworkTests"));
			UPrefixedEntry.Suites = { TEXT("UFooSuite") };

			const bool bAllowsBareFromUPrefixedEntry = FModularTestRunner::DoesEntryAllowSuite(UPrefixedEntry, TEXT("FooSuite"));
			TEST_ASSERT_TRUE(TEXT("U-prefixed entry matches bare UClass::GetName() result"), bAllowsBareFromUPrefixedEntry);
		});
	});

	Describe(TEXT("TagFilter compose"), [this]()
	{
		It(TEXT("wraps both as (Global) AND (Entry) when populated"), [this]()
		{
			const FString Composed = FModularTestRunner::ComposeTagFilterForTest(TEXT("[Critical]"), TEXT("[Smoke]"));
			TEST_ASSERT_EQUAL_STRING(TEXT("(Global) AND (Entry)"), Composed, TEXT("([Critical]) AND ([Smoke])"));
		});

		It(TEXT("returns entry alone when global empty"), [this]()
		{
			const FString OnlyEntry = FModularTestRunner::ComposeTagFilterForTest(FString(), TEXT("[Smoke]"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Entry only"), OnlyEntry, TEXT("[Smoke]"));
		});

		It(TEXT("returns global alone when entry empty"), [this]()
		{
			const FString OnlyGlobal = FModularTestRunner::ComposeTagFilterForTest(TEXT("[Critical]"), FString());
			TEST_ASSERT_EQUAL_STRING(TEXT("Global only"), OnlyGlobal, TEXT("[Critical]"));
		});

		It(TEXT("returns empty when both empty"), [this]()
		{
			const FString BothEmpty = FModularTestRunner::ComposeTagFilterForTest(FString(), FString());
			TEST_ASSERT_TRUE(TEXT("Both empty yields empty"), BothEmpty.IsEmpty());
		});
	});

	Describe(TEXT("File scope narrowing"), [this]()
	{
		// MTF's own capture drops warning logs unless bCaptureWarningLogs is on, so AddExpectedError cannot see one.
		struct FScopedWarningSink : FOutputDevice
		{
			explicit FScopedWarningSink(const TCHAR* InNeedle)
				: Needle(InNeedle)
			{
				GLog->AddOutputDevice(this);
			}

			virtual ~FScopedWarningSink()
			{
				GLog->RemoveOutputDevice(this);
			}

			virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
			{
				if (Verbosity == ELogVerbosity::Warning && FCString::Strifind(Message, *Needle) != nullptr)
				{
					++MatchCount;
				}
			}

			// The redirector can hand records to devices off the logging thread, so drain it before reading the tally.
			int32 FlushAndCountMatches()
			{
				GLog->FlushThreadedLogs();
				return MatchCount;
			}

			FString Needle;
			int32 MatchCount = 0;
		};

		It(TEXT("ANDs the file TagFilter onto the resolved entry's own filter"), [this]()
		{
			FModularTestConfigEntry ResolvedEntry;
			ResolvedEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionA"));
			ResolvedEntry.TagFilter = TEXT("[Smoke]");

			FModularTestConfigEntry ScopeEntry;
			ScopeEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("PluginUnderTest"));
			ScopeEntry.TagFilter = TEXT("[Critical]");

			TEST_REQUIRE_FALSE(TEXT("Resolved entry carries a filter to compose onto"), ResolvedEntry.TagFilter.IsEmpty());

			TOptional<FModularTestConfigEntry> Narrowed = FModularTestRunner::NarrowEntryToScope(ResolvedEntry, ScopeEntry);

			TEST_REQUIRE_TRUE(TEXT("Entry survives the scope"), Narrowed.IsSet());
			TEST_ASSERT_EQUAL_STRING(TEXT("File filter ANDs onto the entry filter"), Narrowed->TagFilter, TEXT("([Critical]) AND ([Smoke])"));
		});

		It(TEXT("uses the file TagFilter alone when the resolved entry has none"), [this]()
		{
			FModularTestConfigEntry ResolvedEntry;
			ResolvedEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionA"));

			FModularTestConfigEntry ScopeEntry;
			ScopeEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("PluginUnderTest"));
			ScopeEntry.TagFilter = TEXT("[Critical]");

			TEST_REQUIRE_TRUE(TEXT("Resolved entry starts unfiltered"), ResolvedEntry.TagFilter.IsEmpty());

			TOptional<FModularTestConfigEntry> Narrowed = FModularTestRunner::NarrowEntryToScope(ResolvedEntry, ScopeEntry);

			TEST_REQUIRE_TRUE(TEXT("Entry survives the scope"), Narrowed.IsSet());
			TEST_ASSERT_EQUAL_STRING(TEXT("File filter stands alone"), Narrowed->TagFilter, TEXT("[Critical]"));
		});

		It(TEXT("intersects the file Suites with a resolved entry that lists suites"), [this]()
		{
			FModularTestConfigEntry ResolvedEntry;
			ResolvedEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionA"));
			ResolvedEntry.Suites = { TEXT("UFooSuite"), TEXT("UBarSuite") };

			FModularTestConfigEntry ScopeEntry;
			ScopeEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("PluginUnderTest"));
			ScopeEntry.Suites = { TEXT("UBarSuite"), TEXT("UBazSuite") };

			TEST_REQUIRE_TRUE(TEXT("Resolved entry allows UFooSuite before narrowing"), FModularTestRunner::DoesEntryAllowSuite(ResolvedEntry, TEXT("UFooSuite")));

			TOptional<FModularTestConfigEntry> Narrowed = FModularTestRunner::NarrowEntryToScope(ResolvedEntry, ScopeEntry);

			TEST_REQUIRE_TRUE(TEXT("Entry survives the scope"), Narrowed.IsSet());
			TEST_ASSERT_EQUAL_INT(TEXT("Only the shared suite survives"), Narrowed->Suites.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("Shared suite stays allowed"), FModularTestRunner::DoesEntryAllowSuite(*Narrowed, TEXT("UBarSuite")));
			TEST_ASSERT_FALSE(TEXT("Suite only the resolved entry listed is dropped"), FModularTestRunner::DoesEntryAllowSuite(*Narrowed, TEXT("UFooSuite")));
			TEST_ASSERT_FALSE(TEXT("Suite only the file listed is not added"), FModularTestRunner::DoesEntryAllowSuite(*Narrowed, TEXT("UBazSuite")));
		});

		It(TEXT("takes the file Suites when the resolved entry lists none"), [this]()
		{
			FModularTestConfigEntry ResolvedEntry;
			ResolvedEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionA"));

			FModularTestConfigEntry ScopeEntry;
			ScopeEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("PluginUnderTest"));
			ScopeEntry.Suites = { TEXT("UBarSuite") };

			TEST_REQUIRE_TRUE(TEXT("Resolved entry allows UFooSuite before narrowing"), FModularTestRunner::DoesEntryAllowSuite(ResolvedEntry, TEXT("UFooSuite")));

			TOptional<FModularTestConfigEntry> Narrowed = FModularTestRunner::NarrowEntryToScope(ResolvedEntry, ScopeEntry);

			TEST_REQUIRE_TRUE(TEXT("Entry survives the scope"), Narrowed.IsSet());
			TEST_ASSERT_EQUAL_INT(TEXT("File list becomes the allow-list"), Narrowed->Suites.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("File suite allowed"), FModularTestRunner::DoesEntryAllowSuite(*Narrowed, TEXT("UBarSuite")));
			TEST_ASSERT_FALSE(TEXT("Everything the file did not name is excluded"), FModularTestRunner::DoesEntryAllowSuite(*Narrowed, TEXT("UFooSuite")));
		});

		It(TEXT("drops the entry and warns when the file and the resolved entry share no suite"), [this]()
		{
			FModularTestConfigEntry ResolvedEntry;
			ResolvedEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionA"));
			ResolvedEntry.Suites = { TEXT("UFooSuite") };

			FModularTestConfigEntry ScopeEntry;
			ScopeEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("PluginUnderTest"));
			ScopeEntry.Suites = { TEXT("UBarSuite") };

			TEST_REQUIRE_TRUE(TEXT("Resolved entry allows its own suite before narrowing"), FModularTestRunner::DoesEntryAllowSuite(ResolvedEntry, TEXT("UFooSuite")));

			FScopedWarningSink Sink(TEXT("contributes no tests"));
			TOptional<FModularTestConfigEntry> Narrowed = FModularTestRunner::NarrowEntryToScope(ResolvedEntry, ScopeEntry);

			TEST_ASSERT_FALSE(TEXT("A suite filter that selects nothing runs nothing"), Narrowed.IsSet());
			TEST_ASSERT_EQUAL_INT(TEXT("The drop is announced once in the log"), Sink.FlushAndCountMatches(), 1);
		});

		It(TEXT("leaves an entry untouched when the file asks for neither Suites nor TagFilter"), [this]()
		{
			FModularTestConfigEntry ResolvedEntry;
			ResolvedEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionA"));
			ResolvedEntry.Suites = { TEXT("UFooSuite") };
			ResolvedEntry.TagFilter = TEXT("[Smoke]");
			ResolvedEntry.DependsOnCompanion = FModularTestUnresolvedPluginRef(TEXT("CompanionB"));

			FModularTestConfigEntry ScopeEntry;
			ScopeEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("PluginUnderTest"));

			TOptional<FModularTestConfigEntry> Narrowed = FModularTestRunner::NarrowEntryToScope(ResolvedEntry, ScopeEntry);

			TEST_REQUIRE_TRUE(TEXT("Entry survives the scope"), Narrowed.IsSet());
			TEST_ASSERT_EQUAL_STRING(TEXT("TestPlugin preserved"), Narrowed->TestPlugin.ToString(), TEXT("CompanionA"));
			TEST_ASSERT_EQUAL_STRING(TEXT("TagFilter preserved verbatim"), Narrowed->TagFilter, TEXT("[Smoke]"));
			TEST_ASSERT_EQUAL_INT(TEXT("Suites preserved"), Narrowed->Suites.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("Declared suite still allowed"), FModularTestRunner::DoesEntryAllowSuite(*Narrowed, TEXT("UFooSuite")));
			TEST_ASSERT_FALSE(TEXT("Allow-list not widened"), FModularTestRunner::DoesEntryAllowSuite(*Narrowed, TEXT("UBarSuite")));
			TEST_ASSERT_EQUAL_STRING(TEXT("Then prerequisite preserved"), Narrowed->DependsOnCompanion.ToString(), TEXT("CompanionB"));
		});

		It(TEXT("keeps a duplicate companion entry instead of discarding it"), [this]()
		{
			FModularTestConfig FirstResolved;
			FirstResolved.SourceLabel = TEXT("fixture://first");

			FModularTestConfigEntry FirstEntry;
			FirstEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionA"));
			FirstEntry.Suites = { TEXT("UFooSuite") };
			FirstResolved.Entries.Add(FirstEntry);

			FModularTestConfig SecondResolved;
			SecondResolved.SourceLabel = TEXT("fixture://second");

			FModularTestConfigEntry DuplicateEntry;
			DuplicateEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionA"));
			SecondResolved.Entries.Add(DuplicateEntry);

			FModularTestConfigEntry SecondEntry;
			SecondEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionB"));
			SecondResolved.Entries.Add(SecondEntry);

			TMap<FString, FModularTestConfig> ConfigsByParent;
			FModularTestRunner::AddScopedConfigForParent(ConfigsByParent, TEXT("SharedParent"), nullptr, FirstResolved);
			FModularTestRunner::AddScopedConfigForParent(ConfigsByParent, TEXT("SharedParent"), nullptr, SecondResolved);

			const FModularTestConfig* Merged = ConfigsByParent.Find(TEXT("SharedParent"));
			TEST_REQUIRE_TRUE(TEXT("Parent present"), Merged != nullptr);
			TEST_ASSERT_EQUAL_INT(TEXT("Duplicate companion kept alongside the new one"), Merged->Entries.Num(), 3);
			TEST_ASSERT_EQUAL_STRING(TEXT("First config keeps the source label"), Merged->SourceLabel, TEXT("fixture://first"));

			const FModularTestConfigEntry* KeptFirst = Merged->FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("CompanionA")));
			TEST_REQUIRE_TRUE(TEXT("First entry kept"), KeptFirst != nullptr);
			TEST_ASSERT_TRUE(TEXT("First entry scope still runs"), FModularTestRunner::DoesEntryAllowSuite(*KeptFirst, TEXT("UFooSuite")));
			TEST_ASSERT_FALSE(TEXT("The first entry is not widened by the duplicate"), FModularTestRunner::DoesEntryAllowSuite(*KeptFirst, TEXT("UBarSuite")));
			TEST_ASSERT_TRUE(TEXT("The duplicate keeps its own open entry rather than being dropped"), Merged->Entries[1].Suites.IsEmpty());
		});

		// Every other record site in the waterfall completion is stale-guarded; an unguarded one lets a superseded run
		// drop a failure reason into the run that replaced it.
		LatentIt(TEXT("does not record a narrowed-away scope for a run that was superseded"), [this](TFunction<void()> Done)
		{
			struct FStaleScopeState
			{
				~FStaleScopeState()
				{
					IModularFeatures::Get().UnregisterModularFeature(IModularTestResolver::FeatureName, &Resolver.Get());
					UE::MTF::ResetCompanionFailureReasons();
				}

				UE::MTF::SelfTests::FMTFSelfTestResolverIsolation Isolation;
				TSharedRef<UE::MTF::SelfTests::FMTFSelfTestFallbackResolver> Resolver = MakeShared<UE::MTF::SelfTests::FMTFSelfTestFallbackResolver>();
			};
			TSharedRef<FStaleScopeState> State = MakeShared<FStaleScopeState>();

			// Kept outside State: the handler lives on the resolver State owns, so capturing State there cycles and the real resolvers never come back.
			TSharedRef<bool> WentStale = MakeShared<bool>(false);

			FModularTestConfig ResolvedConfig;
			FModularTestConfigEntry ResolvedEntry;
			ResolvedEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("StaleScopeCompanion"));
			ResolvedEntry.Suites = { TEXT("UOfferedSuite") };
			ResolvedConfig.Entries.Add(MoveTemp(ResolvedEntry));

			FModularTestConfigEntry ScopeEntry;
			ScopeEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("StaleScopeRef"));
			ScopeEntry.Suites = { TEXT("USuiteTheParentDoesNotOffer") };

			// Non-vacuity: the very inputs the stale run carries do produce a reason when a live run merges them.
			TMap<FString, FModularTestConfig> ProbeConfigs;
			TArray<FString> ProbeReasons;
			{
				FScopedWarningSink ProbeSink(TEXT("contributes no tests"));
				FModularTestRunner::AddScopedConfigForParent(ProbeConfigs, TEXT("StaleScopeParent"), &ScopeEntry, ResolvedConfig, &ProbeReasons);
			}
			// Bound before the first require: an early return that skips Done hangs the spec until timeout.
			ON_SCOPE_EXIT
			{
				Done();
			};

			TEST_REQUIRE_EQUAL_INT(TEXT("These inputs really do narrow the parent away"), ProbeReasons.Num(), 1);

			State->Resolver->OnResolvePluginTestConfigs = [WentStale, ResolvedConfig](TConstArrayView<FModularTestUnresolvedPluginRef> PluginsToResolve, TFunction<void(TArray<FModularTestResolvedConfigResult>)> OnComplete, TFunction<bool()>)
			{
				TArray<FModularTestResolvedConfigResult> Results;

				for (const FModularTestUnresolvedPluginRef& Requested : PluginsToResolve)
				{
					const TSharedRef<IModularTestResolvedConfigHandle> Handle = MakeShared<FBasicModularTestResolvedConfigHandle>(TEXT("StaleScopeResolved"), TEXT("StaleScopeParent"), ResolvedConfig, TWeakPtr<IModularTestResolver>());
					Results.Add({ Requested, MakeValue(Handle) });
				}

				// Superseded between the resolver answering and the completion running, which is the race the guard covers.
				*WentStale = true;

				OnComplete(MoveTemp(Results));
			};

			IModularFeatures::Get().RegisterModularFeature(IModularTestResolver::FeatureName, &State->Resolver.Get());

			FModularTestRunParams Params;
			Params.PluginNames.Add(FModularTestUnresolvedPluginRef(TEXT("StaleScopeRef")));
			Params.RequestedScope.Entries.Add(ScopeEntry);

			UE::MTF::ResetCompanionFailureReasons();
			FScopedWarningSink Sink(TEXT("contributes no tests"));

			FModularTestRunner::DiscoverTestCompanions(Params, [this, State, WentStale](TMap<FString, FModularTestConfig> Result) mutable
			{
				TEST_REQUIRE_TRUE(TEXT("The run really was superseded before its completion ran"), *WentStale);

				FString StaleReason;
				TEST_ASSERT_FALSE(TEXT("A superseded run records nothing into the run that replaced it"), UE::MTF::FindCompanionFailureReason(TEXT("StaleScopeRef"), StaleReason));
			},
			[WentStale]() { return *WentStale; });
		});

		// Ref, scope key and resolved parent are three different names here, so a lookup keyed on the parent cannot pass.
		LatentIt(TEXT("applies a file scope keyed by the ref the caller named, not by the parent that ref resolves to"), [this](TFunction<void()> Done)
		{
			struct FScopeKeyingState
			{
				~FScopeKeyingState()
				{
					IModularFeatures::Get().UnregisterModularFeature(IModularTestResolver::FeatureName, &Resolver.Get());
				}

				// Declared first so it isolates before Resolver registers, and restores after Resolver is unregistered.
				UE::MTF::SelfTests::FMTFSelfTestResolverIsolation Isolation;
				TSharedRef<UE::MTF::SelfTests::FMTFSelfTestFallbackResolver> Resolver = MakeShared<UE::MTF::SelfTests::FMTFSelfTestFallbackResolver>();
			};
			TSharedRef<FScopeKeyingState> State = MakeShared<FScopeKeyingState>();

			State->Resolver->OnResolvePluginTestConfigs = [](TConstArrayView<FModularTestUnresolvedPluginRef> PluginsToResolve, TFunction<void(TArray<FModularTestResolvedConfigResult>)> OnComplete, TFunction<bool()>)
			{
				FModularTestConfig ResolvedConfig;

				FModularTestConfigEntry ResolvedEntry;
				ResolvedEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("ScopeKeyingCompanion"));
				ResolvedConfig.Entries.Add(MoveTemp(ResolvedEntry));

				TArray<FModularTestResolvedConfigResult> Results;

				for (const FModularTestUnresolvedPluginRef& Requested : PluginsToResolve)
				{
					const TSharedRef<IModularTestResolvedConfigHandle> Handle = MakeShared<FBasicModularTestResolvedConfigHandle>(TEXT("ScopeKeyingResolved"), TEXT("ScopeKeyingParent"), ResolvedConfig, TWeakPtr<IModularTestResolver>());
					Results.Add({ Requested, MakeValue(Handle) });
				}

				OnComplete(MoveTemp(Results));
			};

			IModularFeatures::Get().RegisterModularFeature(IModularTestResolver::FeatureName, &State->Resolver.Get());

			FModularTestRunParams Params;
			Params.PluginNames.Add(FModularTestUnresolvedPluginRef(TEXT("ScopeKeyingRef")));

			FModularTestConfigEntry ScopeEntry;
			ScopeEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("ScopeKeyingRef"));
			ScopeEntry.Suites = { TEXT("UScopedSuite") };
			Params.RequestedScope.Entries.Add(MoveTemp(ScopeEntry));

			FModularTestRunner::DiscoverTestCompanions(Params, [this, Done, State](TMap<FString, FModularTestConfig> Result) mutable
			{
				// A TEST_REQUIRE below returns early, and a latent spec that never calls Done hangs instead of reporting.
				ON_SCOPE_EXIT
				{
					Done();
				};

				const FModularTestConfig* Config = Result.Find(TEXT("ScopeKeyingParent"));

				TEST_REQUIRE_TRUE(TEXT("The ref resolved to a parent spelled differently from itself"), Config != nullptr);

				const FModularTestConfigEntry* Entry = Config->FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("ScopeKeyingCompanion")));

				TEST_REQUIRE_TRUE(TEXT("The companion entry survives the scope"), Entry != nullptr);
				TEST_ASSERT_TRUE(TEXT("The scope keyed on the ref reached the resolved parent's entry"), FModularTestRunner::DoesEntryAllowSuite(*Entry, TEXT("UScopedSuite")));
				TEST_ASSERT_FALSE(TEXT("Suites the ref did not name are excluded"), FModularTestRunner::DoesEntryAllowSuite(*Entry, TEXT("UOtherSuite")));
			});
		});

		// Keying on the resolved parent would make this scope apply; keying on the caller's ref leaves the entry open.
		LatentIt(TEXT("ignores a file scope keyed by the resolved parent name the caller never asked for"), [this](TFunction<void()> Done)
		{
			struct FParentKeyedScopeState
			{
				~FParentKeyedScopeState()
				{
					IModularFeatures::Get().UnregisterModularFeature(IModularTestResolver::FeatureName, &Resolver.Get());
				}

				UE::MTF::SelfTests::FMTFSelfTestResolverIsolation Isolation;
				TSharedRef<UE::MTF::SelfTests::FMTFSelfTestFallbackResolver> Resolver = MakeShared<UE::MTF::SelfTests::FMTFSelfTestFallbackResolver>();
			};
			TSharedRef<FParentKeyedScopeState> State = MakeShared<FParentKeyedScopeState>();

			State->Resolver->OnResolvePluginTestConfigs = [](TConstArrayView<FModularTestUnresolvedPluginRef> PluginsToResolve, TFunction<void(TArray<FModularTestResolvedConfigResult>)> OnComplete, TFunction<bool()>)
			{
				FModularTestConfig ResolvedConfig;

				FModularTestConfigEntry ResolvedEntry;
				ResolvedEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("ScopeKeyingCompanion"));
				ResolvedConfig.Entries.Add(MoveTemp(ResolvedEntry));

				TArray<FModularTestResolvedConfigResult> Results;

				for (const FModularTestUnresolvedPluginRef& Requested : PluginsToResolve)
				{
					const TSharedRef<IModularTestResolvedConfigHandle> Handle = MakeShared<FBasicModularTestResolvedConfigHandle>(TEXT("ScopeKeyingResolved"), TEXT("ScopeKeyingParent"), ResolvedConfig, TWeakPtr<IModularTestResolver>());
					Results.Add({ Requested, MakeValue(Handle) });
				}

				OnComplete(MoveTemp(Results));
			};

			IModularFeatures::Get().RegisterModularFeature(IModularTestResolver::FeatureName, &State->Resolver.Get());

			FModularTestRunParams Params;
			Params.PluginNames.Add(FModularTestUnresolvedPluginRef(TEXT("ScopeKeyingRef")));

			FModularTestConfigEntry ScopeEntry;
			ScopeEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("ScopeKeyingParent"));
			ScopeEntry.Suites = { TEXT("UScopedSuite") };
			Params.RequestedScope.Entries.Add(MoveTemp(ScopeEntry));

			FModularTestRunner::DiscoverTestCompanions(Params, [this, Done, State](TMap<FString, FModularTestConfig> Result) mutable
			{
				// A TEST_REQUIRE below returns early, and a latent spec that never calls Done hangs instead of reporting.
				ON_SCOPE_EXIT
				{
					Done();
				};

				const FModularTestConfig* Config = Result.Find(TEXT("ScopeKeyingParent"));

				TEST_REQUIRE_TRUE(TEXT("The parent still resolves"), Config != nullptr);

				const FModularTestConfigEntry* Entry = Config->FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("ScopeKeyingCompanion")));

				TEST_REQUIRE_TRUE(TEXT("The companion entry is present"), Entry != nullptr);
				TEST_ASSERT_TRUE(TEXT("A scope keyed on the parent is not applied"), Entry->Suites.IsEmpty());
			});
		});

		// Dropping the parent silently is how a mistyped suite name reaches MaybeExitOnEmptyTests as a clean, green, empty sweep.
		It(TEXT("reports a reason when a scope narrows a parent's every entry away"), [this]()
		{
			FModularTestConfig ResolvedConfig;
			FModularTestConfigEntry ResolvedEntry;
			ResolvedEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionA"));
			ResolvedEntry.Suites = { TEXT("UFooSuite") };
			ResolvedConfig.Entries.Add(MoveTemp(ResolvedEntry));

			FModularTestConfigEntry ScopeEntry;
			ScopeEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("TypoedRef"));
			ScopeEntry.Suites = { TEXT("USuiteThatDoesNotExist") };

			TMap<FString, FModularTestConfig> ConfigsByParent;
			TArray<FString> UnhonouredScopeReasons;
			FScopedWarningSink Sink(TEXT("contributes no tests"));
			FModularTestRunner::AddScopedConfigForParent(ConfigsByParent, TEXT("ResolvedParent"), &ScopeEntry, ResolvedConfig, &UnhonouredScopeReasons);

			TEST_REQUIRE_EQUAL_INT(TEXT("The narrowed-away entry really was dropped"), Sink.FlushAndCountMatches(), 1);
			TEST_ASSERT_TRUE(TEXT("The parent contributes nothing"), ConfigsByParent.IsEmpty());

			TEST_REQUIRE_EQUAL_INT(TEXT("The drop is reported to the caller, which records it under the run's stale guard"), UnhonouredScopeReasons.Num(), 1);
			TEST_ASSERT_FALSE(TEXT("The reason says something"), UnhonouredScopeReasons[0].IsEmpty());
		});

		// A pure merge helper must not reach the process-global failure store itself; a superseded run would write into its replacement.
		It(TEXT("records nothing globally when a scope is narrowed away"), [this]()
		{
			UE::MTF::ResetCompanionFailureReasons();
			ON_SCOPE_EXIT
			{
				UE::MTF::ResetCompanionFailureReasons();
			};

			FModularTestConfig ResolvedConfig;
			FModularTestConfigEntry ResolvedEntry;
			ResolvedEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionA"));
			ResolvedEntry.Suites = { TEXT("UFooSuite") };
			ResolvedConfig.Entries.Add(MoveTemp(ResolvedEntry));

			FModularTestConfigEntry ScopeEntry;
			ScopeEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("TypoedRef"));
			ScopeEntry.Suites = { TEXT("USuiteThatDoesNotExist") };

			TMap<FString, FModularTestConfig> ConfigsByParent;
			TArray<FString> UnhonouredScopeReasons;
			FScopedWarningSink Sink(TEXT("contributes no tests"));
			FModularTestRunner::AddScopedConfigForParent(ConfigsByParent, TEXT("ResolvedParent"), &ScopeEntry, ResolvedConfig, &UnhonouredScopeReasons);

			TEST_REQUIRE_EQUAL_INT(TEXT("The drop really happened"), UnhonouredScopeReasons.Num(), 1);

			FString Reason;
			TEST_ASSERT_FALSE(TEXT("Nothing reached the global failure store"), UE::MTF::FindCompanionFailureReason(TEXT("TypoedRef"), Reason));
		});

		It(TEXT("reports nothing when the scope leaves at least one entry standing"), [this]()
		{
			FModularTestConfig ResolvedConfig;
			FModularTestConfigEntry ResolvedEntry;
			ResolvedEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionA"));
			ResolvedEntry.Suites = { TEXT("UFooSuite") };
			ResolvedConfig.Entries.Add(MoveTemp(ResolvedEntry));

			FModularTestConfigEntry ScopeEntry;
			ScopeEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("GoodRef"));
			ScopeEntry.Suites = { TEXT("UFooSuite") };

			TMap<FString, FModularTestConfig> ConfigsByParent;
			TArray<FString> UnhonouredScopeReasons;
			FModularTestRunner::AddScopedConfigForParent(ConfigsByParent, TEXT("ResolvedParent"), &ScopeEntry, ResolvedConfig, &UnhonouredScopeReasons);

			TEST_REQUIRE_TRUE(TEXT("The parent survived the scope"), ConfigsByParent.Contains(TEXT("ResolvedParent")));
			TEST_ASSERT_EQUAL_INT(TEXT("A surviving parent reports nothing"), UnhonouredScopeReasons.Num(), 0);
		});

		// One (Suites, TagFilter) pair cannot express (X AND [Smoke]) OR Y, so the two refs keep separate entries.
		It(TEXT("keeps both entries when two refs resolve to one parent and name one companion"), [this]()
		{
			FModularTestConfig FirstResolved;
			FModularTestConfigEntry FirstEntry;
			FirstEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionA"));
			FirstResolved.Entries.Add(MoveTemp(FirstEntry));

			FModularTestConfig SecondResolved = FirstResolved;

			FModularTestConfigEntry FirstScope;
			FirstScope.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("FirstRef"));
			FirstScope.Suites = { TEXT("USuiteX") };
			FirstScope.TagFilter = TEXT("[Smoke]");

			FModularTestConfigEntry SecondScope;
			SecondScope.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("SecondRef"));
			SecondScope.Suites = { TEXT("USuiteY") };

			TMap<FString, FModularTestConfig> ConfigsByParent;
			TArray<FString> UnhonouredScopeReasons;
			FModularTestRunner::AddScopedConfigForParent(ConfigsByParent, TEXT("SharedParent"), &FirstScope, FirstResolved, &UnhonouredScopeReasons);
			FModularTestRunner::AddScopedConfigForParent(ConfigsByParent, TEXT("SharedParent"), &SecondScope, SecondResolved, &UnhonouredScopeReasons);

			const FModularTestConfig* Merged = ConfigsByParent.Find(TEXT("SharedParent"));
			TEST_REQUIRE_TRUE(TEXT("The parent is present"), Merged != nullptr);
			TEST_REQUIRE_EQUAL_INT(TEXT("Both refs keep an entry instead of one overwriting the other"), Merged->Entries.Num(), 2);

			TEST_ASSERT_TRUE(TEXT("The first ref's entry keeps its own suite"), FModularTestRunner::DoesEntryAllowSuite(Merged->Entries[0], TEXT("USuiteX")));
			TEST_ASSERT_FALSE(TEXT("And is not widened by the second"), FModularTestRunner::DoesEntryAllowSuite(Merged->Entries[0], TEXT("USuiteY")));
			TEST_ASSERT_EQUAL_STRING(TEXT("The first ref's filter is intact"), Merged->Entries[0].TagFilter, TEXT("[Smoke]"));

			TEST_ASSERT_TRUE(TEXT("The second ref's entry keeps its own suite"), FModularTestRunner::DoesEntryAllowSuite(Merged->Entries[1], TEXT("USuiteY")));
			TEST_ASSERT_FALSE(TEXT("And is not narrowed by the first"), FModularTestRunner::DoesEntryAllowSuite(Merged->Entries[1], TEXT("USuiteX")));
			TEST_ASSERT_TRUE(TEXT("The second ref asked for no filter and still has none"), Merged->Entries[1].TagFilter.IsEmpty());

			TEST_ASSERT_EQUAL_INT(TEXT("Nothing is unhonoured, so nothing is reported"), UnhonouredScopeReasons.Num(), 0);
		});

		// Deleting the RequestedScope assignment leaves the plugin list correct and the whole feature inert, so pin both halves.
		It(TEXT("carries a test config file's scope onto the run params, not just its plugin list"), [this]()
		{
			const FString TempPath = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("MTF_ScopeWiring.testconfig.json"));
			const FString ArrayJson = TEXT(R"json([{ "TestPlugin": "AlphaPlugin", "TagFilter": "[Smoke]" }, { "TestPlugin": "BetaPlugin", "Suites": ["UBarSuite"] }])json");
			TEST_REQUIRE_TRUE(TEXT("Fixture file written"), FFileHelper::SaveStringToFile(ArrayJson, *TempPath));
			ON_SCOPE_EXIT
			{
				IFileManager::Get().Delete(*TempPath);
			};

			TOptional<FModularTestConfig> FileConfig = FModularTestDiscovery::LoadTestConfigFromFile(TempPath);
			TEST_REQUIRE_TRUE(TEXT("Fixture parses"), FileConfig.IsSet());

			FModularTestRunParams Params;
			FModularTestRunner::ApplyTestConfigFileToRunParams(MoveTemp(*FileConfig), Params);

			TEST_ASSERT_EQUAL_INT(TEXT("Both entries become run targets"), Params.PluginNames.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("First target named"), Params.PluginNames.Contains(FModularTestUnresolvedPluginRef(TEXT("AlphaPlugin"))));

			const FModularTestConfigEntry* AlphaScope = Params.RequestedScope.FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("AlphaPlugin")));
			const FModularTestConfigEntry* BetaScope = Params.RequestedScope.FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("BetaPlugin")));

			TEST_REQUIRE_TRUE(TEXT("The file's scope reached the run params"), AlphaScope != nullptr && BetaScope != nullptr);
			TEST_ASSERT_EQUAL_STRING(TEXT("The first entry's TagFilter survived"), AlphaScope->TagFilter, TEXT("[Smoke]"));
			TEST_ASSERT_TRUE(TEXT("The second entry's suite survived"), FModularTestRunner::DoesEntryAllowSuite(*BetaScope, TEXT("UBarSuite")));
			TEST_ASSERT_FALSE(TEXT("And narrows, rather than admitting everything"), FModularTestRunner::DoesEntryAllowSuite(*BetaScope, TEXT("UFooSuite")));
		});

		It(TEXT("keeps each ref's scope to itself when two refs resolve to one parent"), [this]()
		{
			FModularTestConfig AlphaResolved;
			FModularTestConfigEntry AlphaEntry;
			AlphaEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionA"));
			AlphaResolved.Entries.Add(AlphaEntry);

			FModularTestConfig BetaResolved;
			FModularTestConfigEntry BetaEntry;
			BetaEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionB"));
			BetaResolved.Entries.Add(BetaEntry);

			FModularTestConfigEntry AlphaScope;
			AlphaScope.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("AlphaRef"));
			AlphaScope.TagFilter = TEXT("[Critical]");

			FModularTestConfigEntry BetaScope;
			BetaScope.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("BetaRef"));
			BetaScope.Suites = { TEXT("UBarSuite") };

			TMap<FString, FModularTestConfig> ConfigsByParent;
			FModularTestRunner::AddScopedConfigForParent(ConfigsByParent, TEXT("SharedParent"), &AlphaScope, AlphaResolved);
			FModularTestRunner::AddScopedConfigForParent(ConfigsByParent, TEXT("SharedParent"), &BetaScope, BetaResolved);

			const FModularTestConfig* Merged = ConfigsByParent.Find(TEXT("SharedParent"));
			TEST_REQUIRE_TRUE(TEXT("Both refs landed on one parent"), Merged != nullptr);
			TEST_REQUIRE_EQUAL_INT(TEXT("Both companions present to compare"), Merged->Entries.Num(), 2);

			const FModularTestConfigEntry* Alpha = Merged->FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("CompanionA")));
			const FModularTestConfigEntry* Beta = Merged->FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("CompanionB")));
			TEST_REQUIRE_TRUE(TEXT("Both entries found"), Alpha != nullptr && Beta != nullptr);

			TEST_ASSERT_EQUAL_STRING(TEXT("First ref's filter lands on its own entry"), Alpha->TagFilter, TEXT("[Critical]"));
			TEST_ASSERT_TRUE(TEXT("Second ref's suite list did not reach the first entry"), Alpha->Suites.IsEmpty());

			TEST_ASSERT_TRUE(TEXT("Second ref's suite lands on its own entry"), FModularTestRunner::DoesEntryAllowSuite(*Beta, TEXT("UBarSuite")));
			TEST_ASSERT_FALSE(TEXT("Second entry is narrowed, not open"), FModularTestRunner::DoesEntryAllowSuite(*Beta, TEXT("UFooSuite")));
			TEST_ASSERT_TRUE(TEXT("First ref's filter did not reach the second entry"), Beta->TagFilter.IsEmpty());
		});
	});

	Describe(TEXT("Then gate"), [this]()
	{
		It(TEXT("ShouldSkipForUnsatisfiedPrereq skips a dependent whose prerequisite failed"), [this]()
		{
			TMap<FString, TSet<FString>> CompanionDependencies;
			CompanionDependencies.FindOrAdd(TEXT("SceneGraphTests")).Add(TEXT("ModularTestFrameworkTests"));

			TSet<FString> FailedCompanions;
			FailedCompanions.Add(TEXT("ModularTestFrameworkTests"));

			TSet<FString> NoSkips;
			FString Prereq;
			bool bPrereqFailed = false;
			const bool bSkip = FModularTestExecutor::ShouldSkipForUnsatisfiedPrereq(TEXT("SceneGraphTests"), CompanionDependencies, FailedCompanions, NoSkips, Prereq, bPrereqFailed);

			TEST_ASSERT_TRUE(TEXT("Dependent skips when its prerequisite is in FailedCompanions"), bSkip);
			TEST_ASSERT_TRUE(TEXT("Reported as a failure"), bPrereqFailed);
			TEST_ASSERT_EQUAL_STRING(TEXT("Reports the failed prerequisite"), Prereq, TEXT("ModularTestFrameworkTests"));
		});

		It(TEXT("ShouldSkipForUnsatisfiedPrereq skips a dependent whose prerequisite self-skipped, reported as not-failed"), [this]()
		{
			TMap<FString, TSet<FString>> CompanionDependencies;
			CompanionDependencies.FindOrAdd(TEXT("SceneGraphTests")).Add(TEXT("ModularTestFrameworkTests"));

			TSet<FString> NoFailures;
			TSet<FString> SkippedCompanions;
			SkippedCompanions.Add(TEXT("ModularTestFrameworkTests"));

			FString Prereq;
			bool bPrereqFailed = true;
			const bool bSkip = FModularTestExecutor::ShouldSkipForUnsatisfiedPrereq(TEXT("SceneGraphTests"), CompanionDependencies, NoFailures, SkippedCompanions, Prereq, bPrereqFailed);

			TEST_ASSERT_TRUE(TEXT("Dependent skips when its prerequisite is in SkippedCompanions"), bSkip);
			TEST_ASSERT_FALSE(TEXT("Reported as a skip, not a failure"), bPrereqFailed);
			TEST_ASSERT_EQUAL_STRING(TEXT("Names the skipped prerequisite"), Prereq, TEXT("ModularTestFrameworkTests"));
		});

		It(TEXT("ShouldSkipForUnsatisfiedPrereq reports a failure ahead of a skip when both apply"), [this]()
		{
			TMap<FString, TSet<FString>> CompanionDependencies;
			TSet<FString>& Prereqs = CompanionDependencies.FindOrAdd(TEXT("HeavyTests"));
			Prereqs.Add(TEXT("SmokeFailed"));
			Prereqs.Add(TEXT("SmokeSkipped"));

			TSet<FString> FailedCompanions;
			FailedCompanions.Add(TEXT("SmokeFailed"));
			TSet<FString> SkippedCompanions;
			SkippedCompanions.Add(TEXT("SmokeSkipped"));

			FString Prereq;
			bool bPrereqFailed = false;
			const bool bSkip = FModularTestExecutor::ShouldSkipForUnsatisfiedPrereq(TEXT("HeavyTests"), CompanionDependencies, FailedCompanions, SkippedCompanions, Prereq, bPrereqFailed);

			TEST_ASSERT_TRUE(TEXT("Skips"), bSkip);
			TEST_ASSERT_TRUE(TEXT("Failure takes precedence over skip"), bPrereqFailed);
			TEST_ASSERT_EQUAL_STRING(TEXT("Names the failed prerequisite"), Prereq, TEXT("SmokeFailed"));
		});

		It(TEXT("ShouldSkipForUnsatisfiedPrereq does not skip when the prerequisite passed or is absent"), [this]()
		{
			TMap<FString, TSet<FString>> CompanionDependencies;
			CompanionDependencies.FindOrAdd(TEXT("SceneGraphTests")).Add(TEXT("ModularTestFrameworkTests"));

			TSet<FString> NoSkips;
			FString Prereq;
			bool bPrereqFailed = false;

			TSet<FString> NoFailures;
			TEST_ASSERT_FALSE(TEXT("No skip when the prerequisite passed"), FModularTestExecutor::ShouldSkipForUnsatisfiedPrereq(TEXT("SceneGraphTests"), CompanionDependencies, NoFailures, NoSkips, Prereq, bPrereqFailed));

			TSet<FString> UnrelatedFailure;
			UnrelatedFailure.Add(TEXT("SomethingElse"));
			TEST_ASSERT_FALSE(TEXT("No skip when an unrelated companion failed"), FModularTestExecutor::ShouldSkipForUnsatisfiedPrereq(TEXT("SceneGraphTests"), CompanionDependencies, UnrelatedFailure, NoSkips, Prereq, bPrereqFailed));

			TSet<FString> PrereqFailed;
			PrereqFailed.Add(TEXT("ModularTestFrameworkTests"));
			TEST_ASSERT_FALSE(TEXT("No skip for a companion with no declared prerequisite"), FModularTestExecutor::ShouldSkipForUnsatisfiedPrereq(TEXT("CompanionWithNoThen"), CompanionDependencies, PrereqFailed, NoSkips, Prereq, bPrereqFailed));
		});

		It(TEXT("FindUnhostedPrerequisiteEdges rebuilds the edge a refused prerequisite could not resolve"), [this]()
		{
			// Both stores are process-global and both are consulted, so this test owns both ends of the state.
			ON_SCOPE_EXIT{ UE::MTF::ResetCompanionSkipReasons(); UE::MTF::ResetCompanionFailureReasons(); };
			UE::MTF::ResetCompanionSkipReasons();
			UE::MTF::ResetCompanionFailureReasons();
			UE::MTF::RecordCompanionSkipReason(TEXT("PrereqTests"), TEXT("module 'Prereq' is not built into this binary"));

			FModularTestConfigEntry Entry;
			Entry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("DependentTests"));
			Entry.DependsOnCompanion = FModularTestUnresolvedPluginRef(TEXT("PrereqTests"));

			TMap<FString, FModularTestConfig> Configs;
			Configs.Add(TEXT("DependentHarness")).Entries.Add(Entry);

			FModularTestResolvedNameCache ResolvedNameCache;
			ResolvedNameCache.AddResolvedName(Entry.TestPlugin, TEXT("DependentTests"));

			const TArray<FModularTestUnhostedPrerequisite> Unhosted = FModularTestRunner::FindUnhostedPrerequisiteEdges(Configs, ResolvedNameCache);

			TEST_ASSERT_EQUAL_INT(TEXT("One unhosted prerequisite"), Unhosted.Num(), 1);

			if (Unhosted.Num() == 1)
			{
				TEST_ASSERT_EQUAL_STRING(TEXT("Keyed on the dependent"), Unhosted[0].Dependent, TEXT("DependentTests"));
				TEST_ASSERT_EQUAL_STRING(TEXT("Names the unresolved prerequisite"), Unhosted[0].PrerequisiteRef, TEXT("PrereqTests"));
				TEST_ASSERT_FALSE(TEXT("A host refusal is not a failure"), Unhosted[0].bPrerequisiteFailed);
			}
		});

		It(TEXT("FindUnhostedPrerequisiteEdges reports a prerequisite that failed to mount as failed, not refused"), [this]()
		{
			ON_SCOPE_EXIT{ UE::MTF::ResetCompanionSkipReasons(); UE::MTF::ResetCompanionFailureReasons(); };
			UE::MTF::ResetCompanionSkipReasons();
			UE::MTF::ResetCompanionFailureReasons();
			UE::MTF::RecordCompanionFailureReason(TEXT("PrereqTests"), TEXT("resolved plugin 'Prereq' has an unloaded module 'PrereqRuntime'"));

			FModularTestConfigEntry Entry;
			Entry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("DependentTests"));
			Entry.DependsOnCompanion = FModularTestUnresolvedPluginRef(TEXT("PrereqTests"));

			TMap<FString, FModularTestConfig> Configs;
			Configs.Add(TEXT("DependentHarness")).Entries.Add(Entry);

			FModularTestResolvedNameCache ResolvedNameCache;
			ResolvedNameCache.AddResolvedName(Entry.TestPlugin, TEXT("DependentTests"));

			// A failure with no skip reason beside it is the whole point: the failure map alone must produce the edge.
			const TArray<FModularTestUnhostedPrerequisite> FailureOnly = FModularTestRunner::FindUnhostedPrerequisiteEdges(Configs, ResolvedNameCache);

			TEST_ASSERT_EQUAL_INT(TEXT("A failure reason alone produces the edge"), FailureOnly.Num(), 1);

			if (FailureOnly.Num() == 1)
			{
				TEST_ASSERT_TRUE(TEXT("A mount failure is carried as a failure so the dependent skips as failure-driven"), FailureOnly[0].bPrerequisiteFailed);
			}

			UE::MTF::RecordCompanionSkipReason(TEXT("PrereqTests"), TEXT("module 'Prereq' is not built into this binary"));

			const TArray<FModularTestUnhostedPrerequisite> BothRecorded = FModularTestRunner::FindUnhostedPrerequisiteEdges(Configs, ResolvedNameCache);

			TEST_ASSERT_EQUAL_INT(TEXT("Both reasons still produce one edge"), BothRecorded.Num(), 1);

			if (BothRecorded.Num() == 1)
			{
				TEST_ASSERT_TRUE(TEXT("The failure outranks the refusal when both maps hold the ref"), BothRecorded[0].bPrerequisiteFailed);
			}
		});

		It(TEXT("FindUnhostedPrerequisiteEdges keys a refused verse-path prerequisite on the path exactly as authored"), [this]()
		{
			ON_SCOPE_EXIT{ UE::MTF::ResetCompanionSkipReasons(); UE::MTF::ResetCompanionFailureReasons(); };
			UE::MTF::ResetCompanionSkipReasons();
			UE::MTF::ResetCompanionFailureReasons();

			const FString PrerequisiteVersePath = TEXT("/user@domain.com/PrereqTests");

			// The resolver records refusals under the ref as submitted, so a verse path must round-trip unnormalized.
			UE::MTF::RecordCompanionSkipReason(PrerequisiteVersePath, TEXT("does not resolve to a plugin name in this process"));

			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "/user@domain.com/PrereqTests", "Then": [ { "TestPlugin": "DependentTests" } ] }
				]
			)json");

			FModularTestConfig ParsedConfig;
			TEST_REQUIRE_TRUE(TEXT("A verse-path Then parent parses"), ParseEntriesArrayJsonForTest(Json, TEXT("fixture://verse-then"), ParsedConfig));
			TEST_REQUIRE_EQUAL_INT(TEXT("The Then flattens to two entries"), ParsedConfig.Entries.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("The dependent's edge names the verse path verbatim"), ParsedConfig.Entries[1].DependsOnCompanion.ToString(), PrerequisiteVersePath);

			TMap<FString, FModularTestConfig> Configs;
			Configs.Add(TEXT("DependentHarness")) = ParsedConfig;

			FModularTestResolvedNameCache ResolvedNameCache;
			ResolvedNameCache.AddResolvedName(FModularTestUnresolvedPluginRef(TEXT("DependentTests")), TEXT("DependentTests"));

			const TArray<FModularTestUnhostedPrerequisite> Unhosted = FModularTestRunner::FindUnhostedPrerequisiteEdges(Configs, ResolvedNameCache);

			TEST_ASSERT_EQUAL_INT(TEXT("The refused verse path produces one edge"), Unhosted.Num(), 1);

			if (Unhosted.Num() == 1)
			{
				TEST_ASSERT_EQUAL_STRING(TEXT("Keyed on the dependent's resolved name"), Unhosted[0].Dependent, TEXT("DependentTests"));
				TEST_ASSERT_EQUAL_STRING(TEXT("And on the verse path, not a plugin name"), Unhosted[0].PrerequisiteRef, PrerequisiteVersePath);
			}
		});

		It(TEXT("FindUnhostedPrerequisiteEdges leaves a verse-path prerequisite that resolved ungated"), [this]()
		{
			ON_SCOPE_EXIT{ UE::MTF::ResetCompanionSkipReasons(); UE::MTF::ResetCompanionFailureReasons(); };
			UE::MTF::ResetCompanionSkipReasons();
			UE::MTF::ResetCompanionFailureReasons();

			const FModularTestUnresolvedPluginRef PrerequisiteRef(TEXT("/user@domain.com/PrereqTests"));
			UE::MTF::RecordCompanionSkipReason(PrerequisiteRef.ToString(), TEXT("does not resolve to a plugin name in this process"));

			FModularTestConfigEntry Entry;
			Entry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("DependentTests"));
			Entry.DependsOnCompanion = PrerequisiteRef;

			TMap<FString, FModularTestConfig> Configs;
			Configs.Add(TEXT("DependentHarness")).Entries.Add(Entry);

			// A verse path that mounted resolves to its plugin NAME, which must still beat the stale refusal.
			FModularTestResolvedNameCache MountedCache;
			MountedCache.AddResolvedName(Entry.TestPlugin, TEXT("DependentTests"));
			MountedCache.AddResolvedName(PrerequisiteRef, TEXT("PrereqTests"));

			TEST_ASSERT_TRUE(TEXT("A mounted verse-path prerequisite gates nothing"), FModularTestRunner::FindUnhostedPrerequisiteEdges(Configs, MountedCache).IsEmpty());
		});

		LatentIt(TEXT("a successful mount clears a skip reason an earlier resolution phase recorded"), [this](TFunction<void()> Done)
		{
			UE::MTF::ResetCompanionSkipReasons();
			UE::MTF::ResetCompanionFailureReasons();

			// The config and mount waterfalls are separate runs and a resolver need not answer both, so a companion can
			// collect a skip while still undownloaded and then mount cleanly. Only the mount clears it.
			UE::MTF::RecordCompanionSkipReason(TEXT("ModularTestFrameworkTests"), TEXT("does not resolve to a plugin name in this process"));

			const TArray<FModularTestUnresolvedPluginRef> Companions = { FModularTestUnresolvedPluginRef(TEXT("ModularTestFrameworkTests")) };

			// The real case is a remote companion downloaded after the config phase, so resolve asynchronously. Cleanup
			// rides the callback rather than this scope: an async mount outlives the body and would reset the planted
			// reason before the check, leaving the test unable to fail.
			TSharedPtr<FScopedCVar<bool>> DeferCompletionOverride = MakeShared<FScopedCVar<bool>>(TEXT("ModularTest.LocalResolver.DeferCompletion"), true, "MTFSelfTests");

			UE::MTF::MountTestCompanions(Companions, [this, Done, DeferCompletionOverride = MoveTemp(DeferCompletionOverride)](TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>> Loaded) mutable
			{
				DeferCompletionOverride.Reset();
				ON_SCOPE_EXIT{ UE::MTF::ResetCompanionSkipReasons(); UE::MTF::ResetCompanionFailureReasons(); };

				TEST_ASSERT_EQUAL_INT(TEXT("The companion really did mount"), Loaded.Num(), 1);

				FString StaleReason;
				TEST_ASSERT_FALSE(TEXT("The companion mounted, so its earlier skip reason is gone"), UE::MTF::FindCompanionSkipReason(TEXT("ModularTestFrameworkTests"), StaleReason));

				Done();
			});
		});

		It(TEXT("FindUnhostedPrerequisiteEdges produces no edge when the dependent itself never mounted"), [this]()
		{
			ON_SCOPE_EXIT{ UE::MTF::ResetCompanionSkipReasons(); UE::MTF::ResetCompanionFailureReasons(); };
			UE::MTF::ResetCompanionSkipReasons();
			UE::MTF::ResetCompanionFailureReasons();
			UE::MTF::RecordCompanionSkipReason(TEXT("PrereqTests"), TEXT("module 'Prereq' is not built into this binary"));

			FModularTestConfigEntry Entry;
			Entry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("DependentTests"));
			Entry.DependsOnCompanion = FModularTestUnresolvedPluginRef(TEXT("PrereqTests"));

			TMap<FString, FModularTestConfig> Configs;
			Configs.Add(TEXT("DependentHarness")).Entries.Add(Entry);

			// Nothing resolved at all: an edge here would key the registry on an empty dependent name.
			FModularTestResolvedNameCache EmptyCache;

			TEST_ASSERT_TRUE(TEXT("An unmounted dependent gates nothing and keys nothing"), FModularTestRunner::FindUnhostedPrerequisiteEdges(Configs, EmptyCache).IsEmpty());
		});

		It(TEXT("FindUnhostedPrerequisiteEdges leaves a prerequisite that mounted and selected nothing ungated"), [this]()
		{
			// Both stores are process-global and both are consulted, so this test owns both ends of the state.
			ON_SCOPE_EXIT{ UE::MTF::ResetCompanionSkipReasons(); UE::MTF::ResetCompanionFailureReasons(); };
			UE::MTF::ResetCompanionSkipReasons();
			UE::MTF::ResetCompanionFailureReasons();

			FModularTestConfigEntry Entry;
			Entry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("DependentTests"));
			Entry.DependsOnCompanion = FModularTestUnresolvedPluginRef(TEXT("PrereqTests"));

			TMap<FString, FModularTestConfig> Configs;
			Configs.Add(TEXT("DependentHarness")).Entries.Add(Entry);

			FModularTestResolvedNameCache MountedCache;
			MountedCache.AddResolvedName(Entry.TestPlugin, TEXT("DependentTests"));
			MountedCache.AddResolvedName(Entry.DependsOnCompanion, TEXT("PrereqTests"));

			// A stale reason alongside a resolved name must lose to the resolve: having mounted is what decides it.
			UE::MTF::RecordCompanionSkipReason(TEXT("PrereqTests"), TEXT("module 'Prereq' is not built into this binary"));
			TEST_ASSERT_TRUE(TEXT("A mounted prerequisite produces no edge even with a reason recorded"), FModularTestRunner::FindUnhostedPrerequisiteEdges(Configs, MountedCache).IsEmpty());

			UE::MTF::ResetCompanionSkipReasons();
			UE::MTF::ResetCompanionFailureReasons();

			FModularTestResolvedNameCache UnsubmittedCache;
			UnsubmittedCache.AddResolvedName(Entry.TestPlugin, TEXT("DependentTests"));

			TEST_ASSERT_TRUE(TEXT("An unresolved prerequisite with neither reason recorded produces no edge"), FModularTestRunner::FindUnhostedPrerequisiteEdges(Configs, UnsubmittedCache).IsEmpty());
		});

		It(TEXT("ShouldSkipForUnsatisfiedPrereq skips if any prerequisite failed when a companion is claimed by multiple parents"), [this]()
		{
			TMap<FString, TSet<FString>> CompanionDependencies;
			TSet<FString>& HeavyPrereqs = CompanionDependencies.FindOrAdd(TEXT("HeavyTests"));
			HeavyPrereqs.Add(TEXT("SmokeA"));
			HeavyPrereqs.Add(TEXT("SmokeB"));

			TSet<FString> NoSkips;
			FString Prereq;
			bool bPrereqFailed = false;

			TSet<FString> OnlyA;
			OnlyA.Add(TEXT("SmokeA"));
			TEST_ASSERT_TRUE(TEXT("Skips when the first prerequisite failed"), FModularTestExecutor::ShouldSkipForUnsatisfiedPrereq(TEXT("HeavyTests"), CompanionDependencies, OnlyA, NoSkips, Prereq, bPrereqFailed));
			TEST_ASSERT_EQUAL_STRING(TEXT("Names SmokeA"), Prereq, TEXT("SmokeA"));

			TSet<FString> OnlyB;
			OnlyB.Add(TEXT("SmokeB"));
			TEST_ASSERT_TRUE(TEXT("Skips when the second prerequisite failed"), FModularTestExecutor::ShouldSkipForUnsatisfiedPrereq(TEXT("HeavyTests"), CompanionDependencies, OnlyB, NoSkips, Prereq, bPrereqFailed));
			TEST_ASSERT_EQUAL_STRING(TEXT("Names SmokeB"), Prereq, TEXT("SmokeB"));

			TSet<FString> NoFailures;
			TEST_ASSERT_FALSE(TEXT("No skip when both prerequisites passed"), FModularTestExecutor::ShouldSkipForUnsatisfiedPrereq(TEXT("HeavyTests"), CompanionDependencies, NoFailures, NoSkips, Prereq, bPrereqFailed));
		});

		It(TEXT("RecordPrereqSuiteFailure records the companion always and the plugin only under -TestDependencies"), [this]()
		{
			TSet<FString> FailedCompanions;
			TSet<FString> FailedPlugins;
			FModularTestExecutor::RecordPrereqSuiteFailure(TEXT("SceneGraphTests"), TEXT("SceneGraph"), false, FailedCompanions, FailedPlugins);
			TEST_ASSERT_TRUE(TEXT("Companion recorded when -TestDependencies is off"), FailedCompanions.Contains(TEXT("SceneGraphTests")));
			TEST_ASSERT_FALSE(TEXT("Plugin not recorded when -TestDependencies is off"), FailedPlugins.Contains(TEXT("SceneGraph")));

			FModularTestExecutor::RecordPrereqSuiteFailure(TEXT("EntityFrameworkTests"), TEXT("EntityFramework"), true, FailedCompanions, FailedPlugins);
			TEST_ASSERT_TRUE(TEXT("Companion recorded when -TestDependencies is on"), FailedCompanions.Contains(TEXT("EntityFrameworkTests")));
			TEST_ASSERT_TRUE(TEXT("Plugin recorded when -TestDependencies is on"), FailedPlugins.Contains(TEXT("EntityFramework")));

			const int32 CompanionsBefore = FailedCompanions.Num();
			const int32 PluginsBefore = FailedPlugins.Num();
			FModularTestExecutor::RecordPrereqSuiteFailure(FString(), FString(), true, FailedCompanions, FailedPlugins);
			TEST_ASSERT_EQUAL_INT(TEXT("Empty companion is not recorded"), FailedCompanions.Num(), CompanionsBefore);
			TEST_ASSERT_EQUAL_INT(TEXT("Empty plugin is not recorded"), FailedPlugins.Num(), PluginsBefore);
		});

		It(TEXT("A recorded suite failure (e.g. teardown) cascades to a dependent"), [this]()
		{
			TSet<FString> FailedCompanions;
			TSet<FString> FailedPlugins;
			FModularTestExecutor::RecordPrereqSuiteFailure(TEXT("ModularTestFrameworkTests"), TEXT("ModularTestFramework"), true, FailedCompanions, FailedPlugins);

			TMap<FString, TSet<FString>> CompanionDependencies;
			CompanionDependencies.FindOrAdd(TEXT("SceneGraphTests")).Add(TEXT("ModularTestFrameworkTests"));

			TSet<FString> NoSkips;
			FString Prereq;
			bool bPrereqFailed = false;
			const bool bSkip = FModularTestExecutor::ShouldSkipForUnsatisfiedPrereq(TEXT("SceneGraphTests"), CompanionDependencies, FailedCompanions, NoSkips, Prereq, bPrereqFailed);

			TEST_ASSERT_TRUE(TEXT("Dependent skips on the recorded suite failure"), bSkip);
			TEST_ASSERT_TRUE(TEXT("Reported as a failure"), bPrereqFailed);
			TEST_ASSERT_EQUAL_STRING(TEXT("Names the prerequisite that failed"), Prereq, TEXT("ModularTestFrameworkTests"));
		});

		It(TEXT("A self-skip cascades transitively down a chain as did-not-run"), [this]()
		{
			TMap<FString, TSet<FString>> CompanionDependencies;
			CompanionDependencies.FindOrAdd(TEXT("B")).Add(TEXT("A"));
			CompanionDependencies.FindOrAdd(TEXT("C")).Add(TEXT("B"));

			TSet<FString> NoFailures;
			TSet<FString> SkippedCompanions;
			SkippedCompanions.Add(TEXT("A"));

			FString Prereq;
			bool bPrereqFailed = true;
			const bool bSkipB = FModularTestExecutor::ShouldSkipForUnsatisfiedPrereq(TEXT("B"), CompanionDependencies, NoFailures, SkippedCompanions, Prereq, bPrereqFailed);
			TEST_ASSERT_TRUE(TEXT("B skips because A did not run"), bSkipB);
			TEST_ASSERT_FALSE(TEXT("B's skip is reported as not-failed"), bPrereqFailed);
			TEST_ASSERT_EQUAL_STRING(TEXT("B names A"), Prereq, TEXT("A"));

			// The executor records a skipping dependent as skipped; simulate that forward record for the next hop.
			SkippedCompanions.Add(TEXT("B"));

			bPrereqFailed = true;
			const bool bSkipC = FModularTestExecutor::ShouldSkipForUnsatisfiedPrereq(TEXT("C"), CompanionDependencies, NoFailures, SkippedCompanions, Prereq, bPrereqFailed);
			TEST_ASSERT_TRUE(TEXT("C skips because B did not run"), bSkipC);
			TEST_ASSERT_FALSE(TEXT("C's skip is reported as not-failed"), bPrereqFailed);
			TEST_ASSERT_EQUAL_STRING(TEXT("C names B"), Prereq, TEXT("B"));
		});
	});

	Describe(TEXT("Mid-run skip"), [this]()
	{
		It(TEXT("ShouldReportMidRunSkip reports a skip for a clean test that asked for one"), [this]()
		{
			TEST_ASSERT_TRUE(TEXT("Clean test with a skip request reports skipped"), FModularTestExecutor::ShouldReportMidRunSkip(true, false, true));
		});

		It(TEXT("ShouldReportMidRunSkip reports nothing when no skip was asked for"), [this]()
		{
			TEST_ASSERT_FALSE(TEXT("Clean test without a request is not a skip"), FModularTestExecutor::ShouldReportMidRunSkip(false, false, true));
			TEST_ASSERT_FALSE(TEXT("Failing test without a request is not a skip"), FModularTestExecutor::ShouldReportMidRunSkip(false, true, true));
		});

		It(TEXT("ShouldReportMidRunSkip lets an unexpected error outrank the skip request"), [this]()
		{
			TEST_ASSERT_FALSE(TEXT("Unexpected error beats the skip request"), FModularTestExecutor::ShouldReportMidRunSkip(true, true, true));
		});

		It(TEXT("ShouldReportMidRunSkip lets an unmet expected error outrank the skip request"), [this]()
		{
			TEST_ASSERT_FALSE(TEXT("Unmet expected error beats the skip request"), FModularTestExecutor::ShouldReportMidRunSkip(true, false, false));
			TEST_ASSERT_FALSE(TEXT("Both error kinds beat the skip request"), FModularTestExecutor::ShouldReportMidRunSkip(true, true, false));
		});
	});

	Describe(TEXT("Run dispatch"), [this]()
	{
		// Synthesize a resolved names mapping for test cases where the configured names are already resolved (raw plugin names)
		auto SynthesizeResolvedNames = 
			[](const TMap<FString, FModularTestConfig>& Configs)
			{
				FModularTestResolvedNameCache ResolvedNameCache;
				for (const TTuple<FString, FModularTestConfig>& ConfigPair : Configs)
				{
					ResolvedNameCache.AddResolvedName(FModularTestUnresolvedPluginRef(ConfigPair.Key), ConfigPair.Key);
					for (const FModularTestConfigEntry& ConfigEntry : ConfigPair.Value.Entries)
					{
						ResolvedNameCache.AddResolvedName(ConfigEntry.TestPlugin, ConfigEntry.TestPlugin.ToString());
					}
				}
				return ResolvedNameCache;
			};

		AfterEach([this]()
		{
			FModularTestConfigRegistry::Get().Invalidate();
		});

		LatentIt(TEXT("resolves by parent plugin name"), [this](TFunction<void()> Done)
		{
			FModularTestRunParams Params;
			Params.PluginNames.Add(FModularTestUnresolvedPluginRef(TEXT("ModularTestFramework")));

			// Enable the deferred local resolver to test the async path
			TSharedPtr<FScopedCVar<bool>> DeferCompletionOverride = MakeShared<FScopedCVar<bool>>(TEXT("ModularTest.LocalResolver.DeferCompletion"), true, "MTFSelfTests");

			FModularTestRunner::DiscoverTestCompanions(Params, [this, Done, DeferCompletionOverride = MoveTemp(DeferCompletionOverride)](TMap<FString, FModularTestConfig> Result) mutable
			{
				DeferCompletionOverride.Reset();

				TEST_ASSERT_TRUE(TEXT("Discovered the parent"), Result.Contains(TEXT("ModularTestFramework")));

				const FModularTestConfig* Config = Result.Find(TEXT("ModularTestFramework"));
				if (Config)
				{
					TEST_ASSERT_TRUE(TEXT("At least one entry"), Config->Entries.Num() > 0);
					if (Config->Entries.Num() > 0)
					{
						TEST_ASSERT_EQUAL_STRING(TEXT("Entry TestPlugin"), Config->Entries[0].TestPlugin.ToString(), TEXT("ModularTestFrameworkTests"));
					}
				}
				Done();
			});
		});

		LatentIt(TEXT("companion-name target mounts itself directly instead of guessing an owning parent"), [this](TFunction<void()> Done)
		{
			FModularTestRunParams Params;
			Params.PluginNames.Add(FModularTestUnresolvedPluginRef(TEXT("ModularTestFrameworkTests")));

			// Enable the deferred local resolver to test the async path
			TSharedPtr<FScopedCVar<bool>> DeferCompletionOverride = MakeShared<FScopedCVar<bool>>(TEXT("ModularTest.LocalResolver.DeferCompletion"), true, "MTFSelfTests");

			FModularTestRunner::DiscoverTestCompanions(Params, [this, Done, DeferCompletionOverride = MoveTemp(DeferCompletionOverride)](TMap<FString, FModularTestConfig> Result) mutable
			{
				DeferCompletionOverride.Reset();

				// Several plugins declare TestConfig entries naming this companion (ModularTestFramework, EntityFramework);
				// naming it directly must mount it as itself, never pick one of those parents and inherit its Suites/TagFilter narrowing.
				TEST_ASSERT_TRUE(TEXT("Resolves keyed by its own name"), Result.Contains(TEXT("ModularTestFrameworkTests")));
				TEST_ASSERT_EQUAL_INT(TEXT("Resolves to exactly one result"), Result.Num(), 1);

				const FModularTestConfig* Config = Result.Find(TEXT("ModularTestFrameworkTests"));
				if (Config)
				{
					TEST_ASSERT_EQUAL_INT(TEXT("Exactly one self entry"), Config->Entries.Num(), 1);
					if (Config->Entries.Num() == 1)
					{
						const FModularTestConfigEntry& Entry = Config->Entries[0];
						TEST_ASSERT_EQUAL_STRING(TEXT("Self entry names itself"), Entry.TestPlugin.ToString(), TEXT("ModularTestFrameworkTests"));
						TEST_ASSERT_TRUE(TEXT("No inherited Suites restriction"), Entry.Suites.IsEmpty());
						TEST_ASSERT_TRUE(TEXT("No inherited TagFilter"), Entry.TagFilter.IsEmpty());
					}
				}
				Done();
			});
		});

		LatentIt(TEXT("companion named alongside its claiming parent registers once, under the parent"), [this](TFunction<void()> Done)
		{
			FModularTestRunParams Params;
			Params.PluginNames.Add(FModularTestUnresolvedPluginRef(TEXT("ModularTestFrameworkTests")));
			Params.PluginNames.Add(FModularTestUnresolvedPluginRef(TEXT("ModularTestFramework")));

			// Companion listed FIRST: batch ownership must be order-independent, so the parent's claim still wins.
			TSharedPtr<FScopedCVar<bool>> DeferCompletionOverride = MakeShared<FScopedCVar<bool>>(TEXT("ModularTest.LocalResolver.DeferCompletion"), true, "MTFSelfTests");

			FModularTestRunner::DiscoverTestCompanions(Params, [this, Done, DeferCompletionOverride = MoveTemp(DeferCompletionOverride)](TMap<FString, FModularTestConfig> Result) mutable
			{
				DeferCompletionOverride.Reset();

				TEST_ASSERT_TRUE(TEXT("Parent resolved"), Result.Contains(TEXT("ModularTestFramework")));
				TEST_ASSERT_FALSE(TEXT("No separate self-keyed result for the claimed companion"), Result.Contains(TEXT("ModularTestFrameworkTests")));

				const FModularTestConfig* Config = Result.Find(TEXT("ModularTestFramework"));
				if (Config)
				{
					int32 CompanionEntryCount = 0;
					for (const FModularTestConfigEntry& Entry : Config->Entries)
					{
						if (Entry.TestPlugin.ToString() == TEXT("ModularTestFrameworkTests"))
						{
							++CompanionEntryCount;
						}
					}
					TEST_ASSERT_EQUAL_INT(TEXT("Companion appears exactly once under the parent"), CompanionEntryCount, 1);
				}
				Done();
			});
		});

		LatentIt(TEXT("plugin with a TestConfig that is not itself a companion gets no self entry"), [this](TFunction<void()> Done)
		{
			// The case uses EntityFramework's TestConfig; engines without that plugin cannot run it.
			if (!IPluginManager::Get().FindPlugin(TEXT("EntityFramework")).IsValid())
			{
				MarkSkipped(TEXT("requires the EntityFramework plugin"));
				Done();
				return;
			}

			FModularTestRunParams Params;
			Params.PluginNames.Add(FModularTestUnresolvedPluginRef(TEXT("EntityFramework")));

			TSharedPtr<FScopedCVar<bool>> DeferCompletionOverride = MakeShared<FScopedCVar<bool>>(TEXT("ModularTest.LocalResolver.DeferCompletion"), true, "MTFSelfTests");

			FModularTestRunner::DiscoverTestCompanions(Params, [this, Done, DeferCompletionOverride = MoveTemp(DeferCompletionOverride)](TMap<FString, FModularTestConfig> Result) mutable
			{
				DeferCompletionOverride.Reset();

				const FModularTestConfig* Config = Result.Find(TEXT("EntityFramework"));
				TEST_ASSERT_TRUE(TEXT("Resolves under its own name"), Config != nullptr);
				if (Config)
				{
					TEST_ASSERT_TRUE(TEXT("Has its own TestConfig entries"), Config->Entries.Num() > 0);

					const bool bHasSelfEntry = Config->FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("EntityFramework"))) != nullptr;
					TEST_ASSERT_FALSE(TEXT("No self entry (not ExplicitlyLoaded, not a companion)"), bHasSelfEntry);
				}
				Done();
			});
		});

		It(TEXT("RunAll sorts depended-on plugins before their dependents"), [this]()
		{
			TArray<FString> PluginNames = { TEXT("ModularTestRunnerEditor"), TEXT("ModularTestFramework") };

			FModularTestRunner::SortByDependencyOrder(PluginNames);

			TEST_ASSERT_EQUAL_INT(TEXT("Two plugins"), PluginNames.Num(), 2);
			if (PluginNames.Num() == 2)
			{
				TEST_ASSERT_EQUAL_STRING(TEXT("ModularTestFramework comes first (depended-on)"), PluginNames[0], TEXT("ModularTestFramework"));
				TEST_ASSERT_EQUAL_STRING(TEXT("ModularTestRunnerEditor comes second (depends on framework)"), PluginNames[1], TEXT("ModularTestRunnerEditor"));
			}
		});

		LatentIt(TEXT("ExpandWithDependencies merges dep TestConfig into the seed Configs map"), [this](TFunction<void()> Done)
		{
			// Heap-allocate the in-out state so it survives past the body lambda's return
			// when the resolver is async (e.g. ModularTest.LocalResolver.DeferCompletion enabled).
			struct FExpandState
			{
				TArray<FString> PluginNames = { TEXT("ModularTestRunnerEditor") };
				TMultiMap<FString, FString> PluginToTestCompanion;
				TMap<FString, FModularTestConfig> Configs;
				FModularTestResolvedNameCache ResolvedNameCache;
				FModularTestCompanionOwners OwnerByCompanion;
			};
			TSharedRef<FExpandState> State = MakeShared<FExpandState>();
			State->PluginToTestCompanion.Add(TEXT("ModularTestRunnerEditor"), TEXT("ModularTestRunnerUITests"));

			FModularTestConfig SeedEntry;
			FModularTestConfigEntry SeedConfigEntry;
			SeedConfigEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("ModularTestRunnerUITests"));
			SeedEntry.Entries.Add(MoveTemp(SeedConfigEntry));
			State->Configs.Add(TEXT("ModularTestRunnerEditor"), MoveTemp(SeedEntry));

			// Enable the deferred local resolver to test the async path
			TSharedPtr<FScopedCVar<bool>> DeferCompletionOverride = MakeShared<FScopedCVar<bool>>(TEXT("ModularTest.LocalResolver.DeferCompletion"), true, "MTFSelfTests");

			FModularTestRunner::ExpandWithDependencies(State->PluginNames, State->PluginToTestCompanion, State->ResolvedNameCache, State->Configs, State->OwnerByCompanion, nullptr,
				[this, Done, State, DeferCompletionOverride = MoveTemp(DeferCompletionOverride)]() mutable
				{
					DeferCompletionOverride.Reset();

					TEST_ASSERT_TRUE(TEXT("Seed entry preserved in same map"), State->Configs.Contains(TEXT("ModularTestRunnerEditor")));
					TEST_ASSERT_TRUE(TEXT("ModularTestFramework dep config merged"), State->Configs.Contains(TEXT("ModularTestFramework")));

					const FModularTestConfig* DepConfig = State->Configs.Find(TEXT("ModularTestFramework"));
					if (DepConfig)
					{
						TEST_ASSERT_TRUE(TEXT("Dep config has entries"), DepConfig->Entries.Num() > 0);
						if (DepConfig->Entries.Num() > 0)
						{
							TEST_ASSERT_EQUAL_STRING(TEXT("Dep entry TestPlugin matches"), DepConfig->Entries[0].TestPlugin.ToString(), TEXT("ModularTestFrameworkTests"));
							TEST_ASSERT_EQUAL_STRING(TEXT("Dep entry TestPlugin resolves"), State->ResolvedNameCache.ResolvePluginName(DepConfig->Entries[0].TestPlugin), TEXT("ModularTestFrameworkTests"));
						}
					}

					TEST_ASSERT_FALSE(TEXT("Transitive dep without TestConfig (ControlFlows) is NOT merged"), State->Configs.Contains(TEXT("ControlFlows")));

					TArray<FString> FrameworkCompanions;
					State->PluginToTestCompanion.MultiFind(TEXT("ModularTestFramework"), FrameworkCompanions);
					TEST_ASSERT_TRUE(TEXT("PluginToTestCompanion gained ModularTestFramework entry"), FrameworkCompanions.Num() > 0);
					if (FrameworkCompanions.Num() > 0)
					{
						TEST_ASSERT_EQUAL_STRING(TEXT("PluginToTestCompanion maps ModularTestFramework to ModularTestFrameworkTests"), FrameworkCompanions[0], TEXT("ModularTestFrameworkTests"));
					}

					TArray<FString> SeedCompanions;
					State->PluginToTestCompanion.MultiFind(TEXT("ModularTestRunnerEditor"), SeedCompanions);
					TEST_ASSERT_EQUAL_INT(TEXT("Seed PluginToTestCompanion entry preserved (no duplicate)"), SeedCompanions.Num(), 1);

					TEST_ASSERT_TRUE(TEXT("PluginNames expanded to include dep"), State->PluginNames.Contains(TEXT("ModularTestFramework")));

					Done();
				});
		});

		// A seed that loses every companion to another owner has no discovery pair, so only the preserve keeps it registered to hold that companion against unmount.
		LatentIt(TEXT("ExpandWithDependencies keeps a seed parent whose every claim was gated out"), [this](TFunction<void()> Done)
		{
			struct FGatedSeedState
			{
				TArray<FString> PluginNames = { TEXT("GatedSeedParent"), TEXT("OwnerSeedParent") };
				TMultiMap<FString, FString> PluginToTestCompanion;
				TMap<FString, FModularTestConfig> Configs;
				FModularTestResolvedNameCache ResolvedNameCache;
				FModularTestCompanionOwners OwnerByCompanion;
			};

			TSharedRef<FGatedSeedState> State = MakeShared<FGatedSeedState>();

			State->PluginToTestCompanion.Add(TEXT("OwnerSeedParent"), TEXT("SharedCompanionTests"));

			FModularTestRunner::ExpandWithDependencies(State->PluginNames, State->PluginToTestCompanion, State->ResolvedNameCache, State->Configs, State->OwnerByCompanion, nullptr,
				[this, Done, State]() mutable
				{
					TEST_ASSERT_TRUE(TEXT("Owner seed parent is kept"), State->PluginNames.Contains(TEXT("OwnerSeedParent")));
					TEST_ASSERT_TRUE(TEXT("Gated-out seed parent is kept"), State->PluginNames.Contains(TEXT("GatedSeedParent")));

					Done();
				});
		});

		// The dependency pass runs after the main pass has already registered, so re-electing an owner there would mount the companion twice.
		LatentIt(TEXT("ExpandWithDependencies leaves the pinned owner's scope alone when a dependency claims its companion"), [this](TFunction<void()> Done)
		{
			struct FDepClaimState
			{
				TArray<FString> PluginNames = { TEXT("ModularTestRunnerEditor") };
				TMultiMap<FString, FString> PluginToTestCompanion;
				TMap<FString, FModularTestConfig> Configs;
				FModularTestResolvedNameCache ResolvedNameCache;
				FModularTestCompanionOwners OwnerByCompanion;
			};
			TSharedRef<FDepClaimState> State = MakeShared<FDepClaimState>();
			State->PluginToTestCompanion.Add(TEXT("ModularTestRunnerEditor"), TEXT("ModularTestRunnerUITests"));

			FModularTestConfig SeedConfig;
			FModularTestConfigEntry SeedConfigEntry;
			SeedConfigEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("ModularTestRunnerUITests"));
			SeedConfig.Entries.Add(MoveTemp(SeedConfigEntry));
			State->Configs.Add(TEXT("ModularTestRunnerEditor"), MoveTemp(SeedConfig));

			FModularTestConfig MainPassConfig;
			FModularTestConfigEntry MainPassEntry;
			MainPassEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("/Alt/ModularTestFrameworkTests"));
			MainPassEntry.Suites.Add(TEXT("UScopedSuite"));
			MainPassConfig.Entries.Add(MoveTemp(MainPassEntry));
			State->Configs.Add(TEXT("MainPassParent"), MoveTemp(MainPassConfig));
			FModularTestCompanionOwner& MainPassOwner = State->OwnerByCompanion.FindOrAdd(TEXT("ModularTestFrameworkTests"));
			MainPassOwner.OwnerName = TEXT("MainPassParent");

			FModularTestRunner::ExpandWithDependencies(State->PluginNames, State->PluginToTestCompanion, State->ResolvedNameCache, State->Configs, State->OwnerByCompanion, nullptr,
				[this, Done, State]() mutable
				{
					TArray<FString> DepCompanions;
					State->PluginToTestCompanion.MultiFind(TEXT("ModularTestFramework"), DepCompanions);

					TEST_ASSERT_FALSE(TEXT("Dependency does not re-register a companion the main pass owns"), DepCompanions.Contains(TEXT("ModularTestFrameworkTests")));
					const FModularTestCompanionOwner* Ownership = State->OwnerByCompanion.Find(TEXT("ModularTestFrameworkTests"));

					TEST_ASSERT_EQUAL_STRING(TEXT("Ownership stays with the main pass"), Ownership ? Ownership->OwnerName : FString(), TEXT("MainPassParent"));

					const FModularTestConfig* MainPassParentConfig = State->Configs.Find(TEXT("MainPassParent"));
					TEST_ASSERT_TRUE(TEXT("Main pass config survives"), MainPassParentConfig != nullptr);

					const FModularTestConfigEntry* MainPassParentEntry = MainPassParentConfig ? MainPassParentConfig->FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("/Alt/ModularTestFrameworkTests"))) : nullptr;
					TEST_ASSERT_TRUE(TEXT("Main pass entry survives"), MainPassParentEntry != nullptr);
					TEST_ASSERT_TRUE(TEXT("The dependency's unconstrained claim does not widen the pinned owner"), MainPassParentEntry && FModularTestRunner::DoesEntryAllowSuite(*MainPassParentEntry, TEXT("UScopedSuite")));
					TEST_ASSERT_FALSE(TEXT("The pinned owner keeps the scope it authored"), MainPassParentEntry && FModularTestRunner::DoesEntryAllowSuite(*MainPassParentEntry, TEXT("UOtherSuite")));

					// The dependency takes whatever the pinned owner's scope leaves, and claims the companion against unmount either way.
					const FModularTestCompanionOwner* Claimed = State->OwnerByCompanion.Find(TEXT("ModularTestFrameworkTests"));
					TEST_ASSERT_TRUE(TEXT("The dependency is recorded as a later claimant"), Claimed && Claimed->ClaimantsInClaimOrder.Contains(TEXT("ModularTestFramework")));
					TEST_ASSERT_TRUE(TEXT("Fully gated-out dependency is still kept in the plugin list"), State->PluginNames.Contains(TEXT("ModularTestFramework")));

					Done();
				});
		});

		// The shared-companion merge only runs on what this returns, so RunAll registering straight off the registry would bypass it.
		LatentIt(TEXT("DiscoverTestCompanions under RunAll returns parent configs carrying their companion entries"), [this](TFunction<void()> Done)
		{
			FModularTestRunParams RunAllParams;
			RunAllParams.bRunAll = true;

			FModularTestRunner::DiscoverTestCompanions(RunAllParams,
				[this, Done](TMap<FString, FModularTestConfig> Configs) mutable
				{
					TEST_ASSERT_TRUE(TEXT("RunAll produced parent configs"), Configs.Num() > 0);

					const FModularTestConfig* FrameworkConfig = Configs.Find(TEXT("ModularTestFramework"));
					TEST_ASSERT_TRUE(TEXT("ModularTestFramework is one of them"), FrameworkConfig != nullptr);
					TEST_ASSERT_TRUE(TEXT("Its companion entry is present for the merge to act on"), FrameworkConfig && FrameworkConfig->FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("ModularTestFrameworkTests"))) != nullptr);

					Done();
				});
		});

		// The caller's scope is keyed by the ref it named, so it has to survive a waterfall that answers under a parent name.
		LatentIt(TEXT("RequestedScope narrows what the resolved parent contributes"), [this](TFunction<void()> Done)
		{
			FModularTestConfigRegistry::Get().EnsureBuilt();

			const FModularTestConfig* Registered = FModularTestConfigRegistry::Get().FindByParentPlugin(TEXT("ModularTestFramework"));
			const FModularTestConfigEntry* UnscopedEntry = Registered ? Registered->FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("ModularTestFrameworkTests"))) : nullptr;

			TEST_ASSERT_TRUE(TEXT("Parent entry is unconstrained before the scope applies"), UnscopedEntry && UnscopedEntry->Suites.IsEmpty() && UnscopedEntry->TagFilter.IsEmpty());

			if (!UnscopedEntry)
			{
				Done();
				return;
			}

			FModularTestRunParams Params;
			Params.PluginNames.Add(FModularTestUnresolvedPluginRef(TEXT("ModularTestFramework")));

			FModularTestConfigEntry ScopeEntry;
			ScopeEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("ModularTestFramework"));
			ScopeEntry.Suites = { TEXT("UDefaultModularTestSuite") };
			ScopeEntry.TagFilter = TEXT("[Smoke]");
			Params.RequestedScope.Entries.Add(MoveTemp(ScopeEntry));

			FModularTestRunner::DiscoverTestCompanions(Params, [this, Done](TMap<FString, FModularTestConfig> Result) mutable
			{
				const FModularTestConfig* Config = Result.Find(TEXT("ModularTestFramework"));
				TEST_ASSERT_TRUE(TEXT("Parent still resolves"), Config != nullptr);

				const FModularTestConfigEntry* Entry = Config ? Config->FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("ModularTestFrameworkTests"))) : nullptr;
				TEST_ASSERT_TRUE(TEXT("Companion entry survives the scope"), Entry != nullptr);

				if (Entry)
				{
					TEST_ASSERT_EQUAL_STRING(TEXT("File TagFilter reached the resolved entry"), Entry->TagFilter, TEXT("[Smoke]"));
					TEST_ASSERT_TRUE(TEXT("File suite allowed"), FModularTestRunner::DoesEntryAllowSuite(*Entry, TEXT("UDefaultModularTestSuite")));
					TEST_ASSERT_FALSE(TEXT("Suites the file did not name are excluded"), FModularTestRunner::DoesEntryAllowSuite(*Entry, TEXT("UFooSuite")));
				}

				Done();
			});
		});

		It(TEXT("registered tests carry their source TestCompanion"), [this]()
		{
			const FModularTestRegistration* Reg = FModularTestRegistry::Get().FindRegistration(TEXT("ModularTestFramework"));
			TEST_ASSERT_TRUE(TEXT("Registration present for ModularTestFramework"), Reg != nullptr);
			if (!Reg)
			{
				return;
			}

			TEST_ASSERT_TRUE(TEXT("Registration has tests"), Reg->TestClasses.Num() > 0);

			int32 ClassesWithCompanion = 0;
			for (const FRegisteredTestClass& Entry : Reg->TestClasses)
			{
				if (!Entry.TestCompanion.IsEmpty())
				{
					++ClassesWithCompanion;
				}
			}

			TEST_ASSERT_EQUAL_INT(TEXT("Every registered class carries a TestCompanion"), ClassesWithCompanion, Reg->TestClasses.Num());
		});

		It(TEXT("multi-entry config: lookup by Bucket.TestCompanion picks the right entry"), [this]()
		{
			FModularTestConfig Config;
			Config.SourceLabel = TEXT("fixture://multi-entry");

			FModularTestConfigEntry EntryA;
			EntryA.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionA"));
			EntryA.Suites = { TEXT("UFooSuite") };
			EntryA.TagFilter = TEXT("[Smoke]");
			Config.Entries.Add(EntryA);

			FModularTestConfigEntry EntryB;
			EntryB.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("CompanionB"));
			EntryB.Suites = { TEXT("UBarSuite") };
			EntryB.TagFilter = TEXT("[Slow]");
			Config.Entries.Add(EntryB);

			const FModularTestConfigEntry* MatchA = Config.FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("CompanionA")));
			TEST_ASSERT_TRUE(TEXT("FindMatchingEntry found entry for CompanionA"), MatchA != nullptr);
			if (MatchA)
			{
				TEST_ASSERT_EQUAL_STRING(TEXT("CompanionA entry TagFilter is [Smoke]"), MatchA->TagFilter, TEXT("[Smoke]"));
				TEST_ASSERT_TRUE(TEXT("CompanionA allows UFooSuite"), FModularTestRunner::DoesEntryAllowSuite(*MatchA, TEXT("UFooSuite")));
				TEST_ASSERT_FALSE(TEXT("CompanionA does NOT allow UBarSuite"), FModularTestRunner::DoesEntryAllowSuite(*MatchA, TEXT("UBarSuite")));
			}

			const FModularTestConfigEntry* MatchB = Config.FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("CompanionB")));
			TEST_ASSERT_TRUE(TEXT("FindMatchingEntry found entry for CompanionB"), MatchB != nullptr);
			if (MatchB)
			{
				TEST_ASSERT_EQUAL_STRING(TEXT("CompanionB entry TagFilter is [Slow]"), MatchB->TagFilter, TEXT("[Slow]"));
				TEST_ASSERT_TRUE(TEXT("CompanionB allows UBarSuite"), FModularTestRunner::DoesEntryAllowSuite(*MatchB, TEXT("UBarSuite")));
				TEST_ASSERT_FALSE(TEXT("CompanionB does NOT allow UFooSuite"), FModularTestRunner::DoesEntryAllowSuite(*MatchB, TEXT("UFooSuite")));
			}

			const FModularTestConfigEntry* MatchMissing = Config.FindMatchingEntry(FModularTestUnresolvedPluginRef(TEXT("CompanionC")));
			TEST_ASSERT_TRUE(TEXT("FindMatchingEntry returns null for unregistered companion"), MatchMissing == nullptr);
		});

		It(TEXT("parser keeps sibling entries that name one TestPlugin more than once"), [this]()
		{
			// Two slices of one companion, which the registration partition then splits between them.
			const FString Json = TEXT(R"json(
				[
					{ "TestPlugin": "FooTests", "TagFilter": "[Fast]" },
					{ "TestPlugin": "FooTests", "TagFilter": "[!JIP]" }
				]
			)json");

			TSharedPtr<FJsonValue> RootValue;
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
			const bool bParsed = FJsonSerializer::Deserialize(Reader, RootValue);
			TEST_ASSERT_TRUE(TEXT("Fixture JSON parses"), bParsed && RootValue.IsValid());

			const TArray<TSharedPtr<FJsonValue>>* ArrayValues = nullptr;
			const bool bIsArray = RootValue->TryGetArray(ArrayValues) && ArrayValues != nullptr;
			TEST_ASSERT_TRUE(TEXT("Fixture is an array"), bIsArray);
			if (!bIsArray)
			{
				return;
			}

			FModularTestConfig Config;
			const bool bOk = FModularTestDiscovery::ParseEntriesArrayForTest(*ArrayValues, TEXT("fixture://dup-tp"), Config);
			TEST_REQUIRE_TRUE(TEXT("Parser accepts a repeated TestPlugin among siblings"), bOk);
			TEST_ASSERT_EQUAL_INT(TEXT("Both slices are kept"), Config.Entries.Num(), 2);

			const TArray<const FModularTestConfigEntry*> Matches = Config.FindMatchingEntries(FModularTestUnresolvedPluginRef(TEXT("FooTests")));
			TEST_REQUIRE_EQUAL_INT(TEXT("Both slices are findable by ref"), Matches.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("The first slice keeps its own tag filter"), Matches[0]->TagFilter, TEXT("[Fast]"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The second slice keeps its own tag filter"), Matches[1]->TagFilter, TEXT("[!JIP]"));
		});

		It(TEXT("AssignSortPriorities walks TestConfig graph depth-first pre-order"), [this, SynthesizeResolvedNames]()
		{
			TMap<FString, FModularTestConfig> Configs;

			FModularTestConfig OuterConfig;
			OuterConfig.SourceLabel = TEXT("fixture://sort-priority-outer");
			FModularTestConfigEntry OuterEntryA;
			OuterEntryA.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("A"));
			OuterConfig.Entries.Add(MoveTemp(OuterEntryA));
			FModularTestConfigEntry OuterEntryB;
			OuterEntryB.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("B"));
			OuterConfig.Entries.Add(MoveTemp(OuterEntryB));
			Configs.Add(TEXT("OuterP"), MoveTemp(OuterConfig));

			FModularTestConfig NestedConfig;
			NestedConfig.SourceLabel = TEXT("fixture://sort-priority-nested");
			FModularTestConfigEntry NestedEntryC;
			NestedEntryC.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("C"));
			NestedConfig.Entries.Add(MoveTemp(NestedEntryC));
			FModularTestConfigEntry NestedEntryD;
			NestedEntryD.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("D"));
			NestedConfig.Entries.Add(MoveTemp(NestedEntryD));
			Configs.Add(TEXT("A"), MoveTemp(NestedConfig));

			TArray<FString> Seeds = { TEXT("OuterP") };
			TMap<FString, int32> NameToPriority;
			FModularTestRunner::AssignSortPriorities(Seeds, Configs, SynthesizeResolvedNames(Configs), NameToPriority);

			TEST_ASSERT_EQUAL_INT(TEXT("C priority"), NameToPriority.FindRef(TEXT("C")), 0);
			TEST_ASSERT_EQUAL_INT(TEXT("D priority"), NameToPriority.FindRef(TEXT("D")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("A priority (after its nested config)"), NameToPriority.FindRef(TEXT("A")), 2);
			TEST_ASSERT_EQUAL_INT(TEXT("B priority"), NameToPriority.FindRef(TEXT("B")), 3);
			TEST_ASSERT_EQUAL_INT(TEXT("OuterP priority (after its entries)"), NameToPriority.FindRef(TEXT("OuterP")), 4);
		});

		It(TEXT("AssignSortPriorities breaks cycles by treating recursion target as leaf"), [this, SynthesizeResolvedNames]()
		{
			AddExpectedError(TEXT("TestConfig cycle detected"), -1);

			TMap<FString, FModularTestConfig> Configs;

			FModularTestConfig ConfigA;
			ConfigA.SourceLabel = TEXT("fixture://cycle-A");
			FModularTestConfigEntry EntryB;
			EntryB.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("B"));
			ConfigA.Entries.Add(MoveTemp(EntryB));
			Configs.Add(TEXT("A"), MoveTemp(ConfigA));

			FModularTestConfig ConfigB;
			ConfigB.SourceLabel = TEXT("fixture://cycle-B");
			FModularTestConfigEntry EntryA;
			EntryA.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("A"));
			ConfigB.Entries.Add(MoveTemp(EntryA));
			Configs.Add(TEXT("B"), MoveTemp(ConfigB));

			TArray<FString> Seeds = { TEXT("A") };
			TMap<FString, int32> NameToPriority;
			FModularTestRunner::AssignSortPriorities(Seeds, Configs, SynthesizeResolvedNames(Configs), NameToPriority);

			TEST_ASSERT_TRUE(TEXT("B assigned a priority despite cycle break"), NameToPriority.Contains(TEXT("B")));
			TEST_ASSERT_TRUE(TEXT("A assigned a priority despite cycle break"), NameToPriority.Contains(TEXT("A")));
			TEST_ASSERT_TRUE(TEXT("B precedes A in priority order"), NameToPriority.FindRef(TEXT("B")) < NameToPriority.FindRef(TEXT("A")));
		});

		It(TEXT("AssignSortPriorities treats a self-referencing config as a leaf without flagging a cycle"), [this, SynthesizeResolvedNames]()
		{
			TMap<FString, FModularTestConfig> Configs;

			FModularTestConfig ConfigSelf;
			ConfigSelf.SourceLabel = TEXT("fixture://self-ref");
			FModularTestConfigEntry SelfEntry;
			SelfEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("SelfPlugin"));
			ConfigSelf.Entries.Add(MoveTemp(SelfEntry));
			Configs.Add(TEXT("SelfPlugin"), MoveTemp(ConfigSelf));

			TArray<FString> Seeds = { TEXT("SelfPlugin") };
			TMap<FString, int32> NameToPriority;
			FModularTestRunner::AssignSortPriorities(Seeds, Configs, SynthesizeResolvedNames(Configs), NameToPriority);

			TEST_ASSERT_TRUE(TEXT("Self-referencing plugin assigned a priority"), NameToPriority.Contains(TEXT("SelfPlugin")));
			TEST_ASSERT_EQUAL_INT(TEXT("Exactly one node assigned"), NameToPriority.Num(), 1);
		});

		It(TEXT("AssignSortPriorities visits a shared dependency once across a diamond"), [this, SynthesizeResolvedNames]()
		{
			TMap<FString, FModularTestConfig> Configs;

			FModularTestConfig ConfigA;
			ConfigA.SourceLabel = TEXT("fixture://diamond-A");
			FModularTestConfigEntry AToB;
			AToB.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("B"));
			ConfigA.Entries.Add(MoveTemp(AToB));
			Configs.Add(TEXT("A"), MoveTemp(ConfigA));

			FModularTestConfig ConfigB;
			ConfigB.SourceLabel = TEXT("fixture://diamond-B");
			FModularTestConfigEntry BToC;
			BToC.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("C"));
			ConfigB.Entries.Add(MoveTemp(BToC));
			FModularTestConfigEntry BToD;
			BToD.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("D"));
			ConfigB.Entries.Add(MoveTemp(BToD));
			Configs.Add(TEXT("B"), MoveTemp(ConfigB));

			FModularTestConfig ConfigD;
			ConfigD.SourceLabel = TEXT("fixture://diamond-D");
			FModularTestConfigEntry DToC;
			DToC.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("C"));
			ConfigD.Entries.Add(MoveTemp(DToC));
			Configs.Add(TEXT("D"), MoveTemp(ConfigD));

			TArray<FString> Seeds = { TEXT("A") };
			TMap<FString, int32> NameToPriority;
			FModularTestRunner::AssignSortPriorities(Seeds, Configs, SynthesizeResolvedNames(Configs), NameToPriority);

			TEST_ASSERT_EQUAL_INT(TEXT("C priority (shared dependency, visited first via B)"), NameToPriority.FindRef(TEXT("C")), 0);
			TEST_ASSERT_EQUAL_INT(TEXT("D priority"), NameToPriority.FindRef(TEXT("D")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("B priority (after both its entries)"), NameToPriority.FindRef(TEXT("B")), 2);
			TEST_ASSERT_EQUAL_INT(TEXT("A priority (seed, last)"), NameToPriority.FindRef(TEXT("A")), 3);
			TEST_ASSERT_EQUAL_INT(TEXT("Each node assigned exactly one priority"), NameToPriority.Num(), 4);
		});

		It(TEXT("AssignSortPriorities breaks a three-node cycle at the back-edge"), [this, SynthesizeResolvedNames]()
		{
			AddExpectedError(TEXT("TestConfig cycle detected"), -1);

			TMap<FString, FModularTestConfig> Configs;

			FModularTestConfig ConfigA;
			ConfigA.SourceLabel = TEXT("fixture://cycle3-A");
			FModularTestConfigEntry AToB;
			AToB.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("B"));
			ConfigA.Entries.Add(MoveTemp(AToB));
			Configs.Add(TEXT("A"), MoveTemp(ConfigA));

			FModularTestConfig ConfigB;
			ConfigB.SourceLabel = TEXT("fixture://cycle3-B");
			FModularTestConfigEntry BToC;
			BToC.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("C"));
			ConfigB.Entries.Add(MoveTemp(BToC));
			Configs.Add(TEXT("B"), MoveTemp(ConfigB));

			FModularTestConfig ConfigC;
			ConfigC.SourceLabel = TEXT("fixture://cycle3-C");
			FModularTestConfigEntry CToA;
			CToA.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("A"));
			ConfigC.Entries.Add(MoveTemp(CToA));
			Configs.Add(TEXT("C"), MoveTemp(ConfigC));

			TArray<FString> Seeds = { TEXT("A") };
			TMap<FString, int32> NameToPriority;
			FModularTestRunner::AssignSortPriorities(Seeds, Configs, SynthesizeResolvedNames(Configs), NameToPriority);

			TEST_ASSERT_EQUAL_INT(TEXT("All three nodes assigned a priority despite the cycle"), NameToPriority.Num(), 3);
			TEST_ASSERT_EQUAL_INT(TEXT("C priority (assigned first as the back-edge breaks)"), NameToPriority.FindRef(TEXT("C")), 0);
			TEST_ASSERT_EQUAL_INT(TEXT("B priority"), NameToPriority.FindRef(TEXT("B")), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("A priority (seed, last)"), NameToPriority.FindRef(TEXT("A")), 2);
		});

		It(TEXT("AssignSortPriorities visits a shared dependency once across two seeds and orders it before both"), [this, SynthesizeResolvedNames]()
		{
			TMap<FString, FModularTestConfig> Configs;

			FModularTestConfig ConfigX;
			ConfigX.SourceLabel = TEXT("fixture://multiseed-X");
			FModularTestConfigEntry XToLib;
			XToLib.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("Lib"));
			ConfigX.Entries.Add(MoveTemp(XToLib));
			Configs.Add(TEXT("X"), MoveTemp(ConfigX));

			FModularTestConfig ConfigY;
			ConfigY.SourceLabel = TEXT("fixture://multiseed-Y");
			FModularTestConfigEntry YToLib;
			YToLib.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("Lib"));
			ConfigY.Entries.Add(MoveTemp(YToLib));
			Configs.Add(TEXT("Y"), MoveTemp(ConfigY));

			TArray<FString> Seeds = { TEXT("X"), TEXT("Y") };
			TMap<FString, int32> NameToPriority;
			FModularTestRunner::AssignSortPriorities(Seeds, Configs, SynthesizeResolvedNames(Configs), NameToPriority);

			TEST_ASSERT_EQUAL_INT(TEXT("Shared dependency assigned exactly once (no per-seed duplicate)"), NameToPriority.Num(), 3);
			TEST_ASSERT_TRUE(TEXT("Shared dependency ordered before its first dependent"), NameToPriority.FindRef(TEXT("Lib")) < NameToPriority.FindRef(TEXT("X")));
			TEST_ASSERT_TRUE(TEXT("Shared dependency ordered before its second dependent"), NameToPriority.FindRef(TEXT("Lib")) < NameToPriority.FindRef(TEXT("Y")));
			TEST_ASSERT_TRUE(TEXT("Dependents get distinct priorities"), NameToPriority.FindRef(TEXT("X")) != NameToPriority.FindRef(TEXT("Y")));
		});

		It(TEXT("AssignSortPriorities breaks a cross-seed cycle without dropping or duplicating nodes"), [this, SynthesizeResolvedNames]()
		{
			AddExpectedError(TEXT("TestConfig cycle detected"), -1);

			TMap<FString, FModularTestConfig> Configs;

			FModularTestConfig ConfigP;
			ConfigP.SourceLabel = TEXT("fixture://crossseed-P");
			FModularTestConfigEntry PToQ;
			PToQ.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("Q"));
			ConfigP.Entries.Add(MoveTemp(PToQ));
			Configs.Add(TEXT("P"), MoveTemp(ConfigP));

			FModularTestConfig ConfigQ;
			ConfigQ.SourceLabel = TEXT("fixture://crossseed-Q");
			FModularTestConfigEntry QToP;
			QToP.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("P"));
			ConfigQ.Entries.Add(MoveTemp(QToP));
			Configs.Add(TEXT("Q"), MoveTemp(ConfigQ));

			TArray<FString> Seeds = { TEXT("P"), TEXT("Q") };
			TMap<FString, int32> NameToPriority;
			FModularTestRunner::AssignSortPriorities(Seeds, Configs, SynthesizeResolvedNames(Configs), NameToPriority);

			TEST_ASSERT_EQUAL_INT(TEXT("Both cycle members assigned exactly once despite being seeds on both sides"), NameToPriority.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("Cycle members get distinct priorities (no collision)"), NameToPriority.FindRef(TEXT("P")) != NameToPriority.FindRef(TEXT("Q")));
		});

		It(TEXT("GetTests stamps each test path with its bucket SortPriority"), [this]()
		{
			FModularTestExecutor Executor;

			TSharedRef<FModularTestBucket> EarlyBucket = MakeShared<FModularTestBucket>();
			TSharedRef<FModularTestBucket> LateBucket = MakeShared<FModularTestBucket>();

			UModularTest* EarlyTest = NewObject<USelfTest_BasicAssertions>(GetTransientPackage());
			UModularTest* LateTest = NewObject<USelfTest_BasicAssertions>(GetTransientPackage());
			TStrongObjectPtr<UModularTest> EarlyGuard(EarlyTest);
			TStrongObjectPtr<UModularTest> LateGuard(LateTest);

			Executor.RegisterBucket(TEXT("Early|Early|S"), EarlyBucket, { TEXT("ModularTest.Early.S.T") }, { EarlyTest }, { FString() }, /*SortPriority=*/0);
			Executor.RegisterBucket(TEXT("Late|Late|S"), LateBucket, { TEXT("ModularTest.Late.S.T") }, { LateTest }, { FString() }, /*SortPriority=*/1);

			TArray<FAutomationTestInfo> Tests;
			Executor.GetTests(Tests);

			int32 EarlyPriority = -1;
			int32 LatePriority = -1;

			for (const FAutomationTestInfo& Info : Tests)
			{
				if (Info.GetDisplayName() == TEXT("ModularTest.Early.S.T"))
				{
					EarlyPriority = Info.GetSortPriority();
				}
				else if (Info.GetDisplayName() == TEXT("ModularTest.Late.S.T"))
				{
					LatePriority = Info.GetSortPriority();
				}
			}

			TEST_ASSERT_EQUAL_INT(TEXT("Early bucket priority stamped onto its test"), EarlyPriority, 0);
			TEST_ASSERT_EQUAL_INT(TEXT("Late bucket priority stamped onto its test"), LatePriority, 1);
		});

		It(TEXT("GetTests excludes tests whose suite cannot run in this process"), [this]()
		{
			FModularTestExecutor Executor;

			TSharedRef<FModularTestBucket> RunnableBucket = MakeShared<FModularTestBucket>();
			TSharedRef<FModularTestBucket> UnrunnableBucket = MakeShared<FModularTestBucket>();

			UModularTestSuite* RunnableSuite = NewObject<USelfTest_AllContextSuite>(GetTransientPackage());
			UModularTestSuite* UnrunnableSuite = NewObject<USelfTest_NoContextSuite>(GetTransientPackage());
			RunnableBucket->Suite = TStrongObjectPtr<UModularTestSuite>(RunnableSuite);
			UnrunnableBucket->Suite = TStrongObjectPtr<UModularTestSuite>(UnrunnableSuite);

			UModularTest* RunnableTest = NewObject<USelfTest_BasicAssertions>(GetTransientPackage());
			UModularTest* UnrunnableTest = NewObject<USelfTest_BasicAssertions>(GetTransientPackage());
			TStrongObjectPtr<UModularTest> RunnableGuard(RunnableTest);
			TStrongObjectPtr<UModularTest> UnrunnableGuard(UnrunnableTest);

			Executor.RegisterBucket(TEXT("Runnable|Runnable|S"), RunnableBucket, { TEXT("ModularTest.Runnable.S.T") }, { RunnableTest }, { FString() }, /*SortPriority=*/0);
			Executor.RegisterBucket(TEXT("Unrunnable|Unrunnable|S"), UnrunnableBucket, { TEXT("ModularTest.Unrunnable.S.T") }, { UnrunnableTest }, { FString() }, /*SortPriority=*/1);

			TArray<FAutomationTestInfo> Tests;
			Executor.GetTests(Tests);

			bool bRunnableEmitted = false;
			bool bUnrunnableEmitted = false;

			for (const FAutomationTestInfo& Info : Tests)
			{
				if (Info.GetDisplayName() == TEXT("ModularTest.Runnable.S.T"))
				{
					bRunnableEmitted = true;
				}
				else if (Info.GetDisplayName() == TEXT("ModularTest.Unrunnable.S.T"))
				{
					bUnrunnableEmitted = true;
				}
			}

			TEST_ASSERT_EQUAL_INT(TEXT("Exactly one of the two registered tests is emitted"), Tests.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("Suite supporting all contexts is emitted"), bRunnableEmitted);
			TEST_ASSERT_FALSE(TEXT("Suite supporting no context is excluded"), bUnrunnableEmitted);
		});

		It(TEXT("FAutomationWorkerSingleTestReply preserves SortPriority across the worker-to-controller round-trip"), [this]()
		{
			FAutomationTestInfo Source(TEXT("BusRoundTrip"), TEXT("BusRoundTrip"), TEXT("BusRoundTrip"), EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter, 1);
			Source.SetSortPriority(7);

			const FAutomationWorkerSingleTestReply Reply(Source);
			const FAutomationTestInfo RoundTripped = Reply.GetTestInfo();

			TEST_ASSERT_EQUAL_INT(TEXT("SortPriority survives the worker reply round-trip"), RoundTripped.GetSortPriority(), 7);
		});
	});

	Describe(TEXT("LiveEvents"), [this]()
	{
		It(TEXT("LiveEvents_MilestoneInheritsActivePhaseContext"), [this]()
		{
			// A local hub keeps these synthetic events away from the process-wide subscribers.
			FModularTestLiveEvents Hub;

			TArray<FModularTestPhaseEvent> Received;
			FDelegateHandle Handle = Hub.OnPhaseEvent.AddLambda([&Received](const FModularTestPhaseEvent& Event) { Received.Add(Event); });
			ON_SCOPE_EXIT{ Hub.OnPhaseEvent.Remove(Handle); };

			FModularTestPhaseEvent Started;
			Started.Type = EModularTestPhaseEventType::PhaseStarted;
			Started.PhaseDisplayName = TEXT("SuiteSetup");
			Started.PluginName = TEXT("FixturePlugin");
			Started.BucketKey = TEXT("FixtureBucket");
			Started.SuiteDisplayName = TEXT("FixtureSuite");
			Hub.EmitPhaseEvent(Started);

			Hub.EmitMilestone(TEXT("backend init complete"), 42.3);

			FModularTestPhaseEvent Completed;
			Completed.Type = EModularTestPhaseEventType::PhaseCompleted;
			Completed.PhaseDisplayName = TEXT("SuiteSetup");
			Hub.EmitPhaseEvent(Completed);

			Hub.EmitMilestone(TEXT("orphan"), 1.0);

			TEST_REQUIRE_EQUAL_INT(TEXT("Four events received"), Received.Num(), 4);

			TEST_ASSERT_EQUAL_STRING(TEXT("Milestone inherits plugin context"), Received[1].PluginName, TEXT("FixturePlugin"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Milestone inherits bucket context"), Received[1].BucketKey, TEXT("FixtureBucket"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Milestone inherits suite context"), Received[1].SuiteDisplayName, TEXT("FixtureSuite"));
			TEST_ASSERT_TRUE(TEXT("Milestone carries duration"), FMath::IsNearlyEqual(Received[1].DurationSeconds, 42.3, 0.01));
			TEST_ASSERT_TRUE(TEXT("Context clears on phase complete"), Received[3].PluginName.IsEmpty());
			TEST_ASSERT_TRUE(TEXT("Bucket context clears on phase complete"), Received[3].BucketKey.IsEmpty());
		});

		It(TEXT("LiveEvents_SuiteSetupOutcomeMapping"), [this]()
		{
			using UE::MTF::MapSuiteSetupOutcome;

			TEST_ASSERT_TRUE(TEXT("Gate-skip wins over everything"), MapSuiteSetupOutcome(true, true, true, true) == EModularTestPhaseOutcome::Skipped);
			TEST_ASSERT_TRUE(TEXT("Timeout outranks the error it also caused"), MapSuiteSetupOutcome(false, true, true, false) == EModularTestPhaseOutcome::TimedOut);
			TEST_ASSERT_TRUE(TEXT("Errors map to Failed"), MapSuiteSetupOutcome(false, false, true, false) == EModularTestPhaseOutcome::Failed);
			TEST_ASSERT_TRUE(TEXT("Clean skip maps to Skipped"), MapSuiteSetupOutcome(false, false, false, true) == EModularTestPhaseOutcome::Skipped);
			TEST_ASSERT_TRUE(TEXT("Healthy setup maps to Completed"), MapSuiteSetupOutcome(false, false, false, false) == EModularTestPhaseOutcome::Completed);
		});
	});

	Describe(TEXT("LiveStatus"), [this]()
	{
		It(TEXT("LiveStatus_BudgetOracle_RunTestBodyWindow"), [this]()
		{
			const FModularTestLiveStatus Status = FModularTestRunner::GetLiveRunStatus();

			TEST_ASSERT_TRUE(TEXT("Run is live from inside a test"), Status.bRunning);
			TEST_ASSERT_EQUAL_STRING(TEXT("Phase is RunTest during the body"), Status.PhaseDisplayName, TEXT("RunTest"));
			TEST_ASSERT_GT_INT(TEXT("Total covers this test"), Status.TotalTests, 0);
			TEST_ASSERT_TRUE(TEXT("Current path is this test"), Status.CurrentTestPath.Contains(TEXT("LiveStatus_BudgetOracle")));

			if (UE::MTF::AreTimeoutsSuppressed())
			{
				TEST_ASSERT_TRUE(TEXT("Suppressed timeouts report unbounded"), Status.PhaseBudgetSeconds == 0.0);
				return;
			}

			const double ExpectedBudget = UMTFTimeoutSettings::Get()->TestTotalSeconds * UE::MTF::GetEffectiveTimeoutScale();
			TEST_ASSERT_TRUE(TEXT("Displayed budget equals the enforced body deadline"), FMath::IsNearlyEqual(Status.PhaseBudgetSeconds, ExpectedBudget, 0.1));
		});

		It(TEXT("LiveStatus_ProgressCountsDispatchedNotReportedOutcomes"), [this]()
		{
			const FModularTestLiveStatus Status = FModularTestRunner::GetLiveRunStatus();

			// This body is dispatched and has not reported, so a completion-driven figure would sit strictly below
			// dispatch. Anchored on this test's own path rather than a pass-derived subtraction, which a skip-heavy
			// earlier pass can drive negative and make any greater-than comparison pass for the wrong reason.
			TEST_ASSERT_GT_INT(TEXT("Dispatch progress counts the test now running"), Status.CompletedTests, 0);
			TEST_ASSERT_TRUE(TEXT("The running test is this one, so it is inside that progress figure"), Status.CurrentTestPath.Contains(TEXT("LiveStatus_ProgressCounts")));

			// No lifecycle assertion here: a live snapshot cannot distinguish an inflated total from a correct one,
			// so that exclusion is asserted against a fixture manifest where a wrong count actually fails.
			TEST_ASSERT_TRUE(TEXT("The live total is a real per-pass test count"), Status.TotalTests > 0);
		});
	});

	Describe(TEXT("LiveWaitHeartbeat"), [this]()
	{
		It(TEXT("LiveWaitHeartbeat_CadenceAndCapGate"), [this]()
		{
			FMTFWaitHeartbeat Heartbeat(TEXT("fixture wait"), 450.0, 1000.0);

			TEST_ASSERT_FALSE(TEXT("Silent before the 10s first emit"), Heartbeat.Tick(1009.0));
			TEST_ASSERT_TRUE(TEXT("First line at 10s"), Heartbeat.Tick(1010.0));
			TEST_ASSERT_FALSE(TEXT("Silent until the 30s repeat"), Heartbeat.Tick(1039.0));
			TEST_ASSERT_TRUE(TEXT("Repeat at 30s"), Heartbeat.Tick(1040.0));

			FMTFWaitHeartbeat DefaultCap(TEXT("default cap"), 10.0, 1000.0);
			TEST_ASSERT_FALSE(TEXT("Sub-30s caps never emit (line would race the timeout log)"), DefaultCap.Tick(1010.0));

			FMTFWaitHeartbeat Unbounded(TEXT("no timeouts"), 0.0, 1000.0);
			TEST_ASSERT_TRUE(TEXT("Unbounded waits always heartbeat"), Unbounded.Tick(1010.0));
		});
	});

	Describe(TEXT("ProgressNotification"), [this]()
	{
		It(TEXT("ProgressNotification_NestedScopesShareTheOwnersToast"), [this]()
		{
			using UE::MTF::FMTFProgressScope;

			UE::MTF::FMTFProgressNotificationTestScope TestScope;
			TEST_ASSERT_FALSE(TEXT("The test scope hides this run's own toast"), FMTFProgressScope::IsNotificationActive());

			FMTFProgressScope Owner = FMTFProgressScope::Acquire(FText::FromString(TEXT("Owner")));
			TEST_ASSERT_TRUE(TEXT("The first scope owns the toast"), Owner.IsOwner());

			{
				FMTFProgressScope Nested = FMTFProgressScope::Acquire(FText::FromString(TEXT("Nested")));
				TEST_ASSERT_FALSE(TEXT("A scope acquired while a toast is open joins it"), Nested.IsOwner());

				Nested.Complete(FText::FromString(TEXT("Nested done")), /*bSuccess*/ true);
				TEST_ASSERT_TRUE(TEXT("A joined scope's Complete leaves the toast open"), FMTFProgressScope::IsNotificationActive());
			}
			TEST_ASSERT_TRUE(TEXT("Releasing a joined scope leaves the toast open"), FMTFProgressScope::IsNotificationActive());

			Owner.Complete(FText::FromString(TEXT("Owner done")), /*bSuccess*/ true);
			TEST_ASSERT_FALSE(TEXT("The owner's Complete closes the toast"), FMTFProgressScope::IsNotificationActive());

			FMTFProgressScope Next = FMTFProgressScope::Acquire(FText::FromString(TEXT("Next")));
			TEST_ASSERT_TRUE(TEXT("A scope acquired after the close opens a new toast"), Next.IsOwner());

			Next.Reset();
			TEST_ASSERT_FALSE(TEXT("Releasing an owner without Complete closes the toast"), FMTFProgressScope::IsNotificationActive());
		});

		It(TEXT("ProgressNotification_CancelRunsHandlersOnceAndLatches"), [this]()
		{
			using UE::MTF::FMTFProgressScope;

			UE::MTF::FMTFProgressNotificationTestScope TestScope;

			FMTFProgressScope Owner = FMTFProgressScope::Acquire(FText::FromString(TEXT("Owner")));
			FMTFProgressScope Nested = FMTFProgressScope::Acquire(FText::FromString(TEXT("Nested")));

			int32 OwnerCancelCount = 0;
			int32 NestedCancelCount = 0;
			Owner.SetCancelHandler([&OwnerCancelCount]()
			{
				++OwnerCancelCount;
			});

			// The runner's real shape: its cancel handler releases scopes, including the one that registered it.
			Nested.SetCancelHandler([&NestedCancelCount, &Nested]()
			{
				++NestedCancelCount;
				Nested.Reset();
			});

			Nested.RequestCancel();
			TEST_ASSERT_EQUAL_INT(TEXT("The owner's handler ran"), OwnerCancelCount, 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The joined scope's handler ran"), NestedCancelCount, 1);
			TEST_ASSERT_FALSE(TEXT("A handler can release its own scope"), Nested.IsValid());
			TEST_ASSERT_TRUE(TEXT("Cancel latches on the shared toast"), Owner.IsCancelRequested());
			TEST_ASSERT_TRUE(TEXT("Cancel alone leaves closing to the owner"), FMTFProgressScope::IsNotificationActive());

			Owner.RequestCancel();
			TEST_ASSERT_EQUAL_INT(TEXT("Handlers run once per toast"), OwnerCancelCount, 1);

			Owner.Reset();
			TEST_ASSERT_FALSE(TEXT("The owner's release closes the canceled toast"), FMTFProgressScope::IsNotificationActive());
		});
	});

#endif
}

void USelfTest_RegistrationContract_Spec::Define()
{
#if WITH_MODULAR_TEST_RUNNER
	Describe(TEXT("Parent assembly"), [this]()
	{
		It(TEXT("echoes every seed name when the union yields any test, including a zero-test parent"), [this]()
		{
			FScopedCVar<const TCHAR*> ScopedGlobalTagFilter(TEXT("Automation.TestTagGlobalFilter"), TEXT(""));

			FModularTestBucket WithTests;
			WithTests.PluginName = TEXT("ContractParentWithTests");
			WithTests.TestCompanion = TEXT("ContractCompanionWithTests");
			WithTests.Tests.Add(TStrongObjectPtr<UModularTest>(NewObject<USelfTest_BasicAssertions>(GetTransientPackage())));

			FModularTestBucket EmptyParent;
			EmptyParent.PluginName = TEXT("ContractParentEmpty");
			EmptyParent.TestCompanion = TEXT("ContractCompanionEmpty");

			TArray<FModularTestBucket> Buckets;
			Buckets.Add(MoveTemp(WithTests));
			Buckets.Add(MoveTemp(EmptyParent));

			const TArray<FString> Union = { TEXT("ContractParentWithTests"), TEXT("ContractParentEmpty") };
			const TMap<FString, FModularTestConfig> NoConfigs;
			const FModularTestResolvedNameCache NoNameCache;
			const FModularTestRunParams NoParams;

			const TArray<FString> Parents = FModularTestRunner::AssembleRegisteredParents(Union, Buckets, NoConfigs, NoNameCache, NoParams);

			TEST_ASSERT_EQUAL_INT(TEXT("Whole union echoed"), Parents.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("Parent with tests echoed"), Parents.Contains(TEXT("ContractParentWithTests")));
			TEST_ASSERT_TRUE(TEXT("Zero-test parent echoed because the union has tests"), Parents.Contains(TEXT("ContractParentEmpty")));
		});

		It(TEXT("ignores the global tag filter"), [this]()
		{
			FModularTestBucket WithTests;
			WithTests.PluginName = TEXT("ContractParentWithTests");
			WithTests.TestCompanion = TEXT("ContractCompanionWithTests");
			WithTests.Tests.Add(TStrongObjectPtr<UModularTest>(NewObject<USelfTest_BasicAssertions>(GetTransientPackage())));

			FModularTestBucket EmptyParent;
			EmptyParent.PluginName = TEXT("ContractParentEmpty");
			EmptyParent.TestCompanion = TEXT("ContractCompanionEmpty");

			TArray<FModularTestBucket> Buckets;
			Buckets.Add(MoveTemp(WithTests));
			Buckets.Add(MoveTemp(EmptyParent));

			const TArray<FString> Union = { TEXT("ContractParentWithTests"), TEXT("ContractParentEmpty") };
			const TMap<FString, FModularTestConfig> NoConfigs;
			const FModularTestResolvedNameCache NoNameCache;
			const FModularTestRunParams NoParams;

			TArray<FString> Parents;

			{
				FScopedCVar<const TCHAR*> ScopedGlobalTagFilter(TEXT("Automation.TestTagGlobalFilter"), TEXT("[NoSuchTagAnywhere]"));
				Parents = FModularTestRunner::AssembleRegisteredParents(Union, Buckets, NoConfigs, NoNameCache, NoParams);
			}

			TEST_ASSERT_EQUAL_INT(TEXT("Whole union echoed despite an unmatched global tag filter"), Parents.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("Parent with tests echoed"), Parents.Contains(TEXT("ContractParentWithTests")));
			TEST_ASSERT_TRUE(TEXT("Zero-test parent echoed"), Parents.Contains(TEXT("ContractParentEmpty")));
		});

		It(TEXT("yields an empty parent list when the whole union has no tests"), [this]()
		{
			FScopedCVar<const TCHAR*> ScopedGlobalTagFilter(TEXT("Automation.TestTagGlobalFilter"), TEXT(""));

			FModularTestBucket FirstEmpty;
			FirstEmpty.PluginName = TEXT("ContractParentEmptyA");
			FirstEmpty.TestCompanion = TEXT("ContractCompanionEmptyA");

			FModularTestBucket SecondEmpty;
			SecondEmpty.PluginName = TEXT("ContractParentEmptyB");
			SecondEmpty.TestCompanion = TEXT("ContractCompanionEmptyB");

			TArray<FModularTestBucket> Buckets;
			Buckets.Add(MoveTemp(FirstEmpty));
			Buckets.Add(MoveTemp(SecondEmpty));

			const TArray<FString> Union = { TEXT("ContractParentEmptyA"), TEXT("ContractParentEmptyB") };
			const TMap<FString, FModularTestConfig> NoConfigs;
			const FModularTestResolvedNameCache NoNameCache;
			const FModularTestRunParams NoParams;

			const TArray<FString> Parents = FModularTestRunner::AssembleRegisteredParents(Union, Buckets, NoConfigs, NoNameCache, NoParams);

			TEST_ASSERT_TRUE(TEXT("Empty union yields an empty parent list"), Parents.IsEmpty());
		});

		It(TEXT("assembles identical parent lists for identical inputs"), [this]()
		{
			FScopedCVar<const TCHAR*> ScopedGlobalTagFilter(TEXT("Automation.TestTagGlobalFilter"), TEXT(""));

			FModularTestBucket WithTests;
			WithTests.PluginName = TEXT("ContractIdempotentParent");
			WithTests.TestCompanion = TEXT("ContractIdempotentCompanion");
			WithTests.Tests.Add(TStrongObjectPtr<UModularTest>(NewObject<USelfTest_BasicAssertions>(GetTransientPackage())));

			TArray<FModularTestBucket> Buckets;
			Buckets.Add(MoveTemp(WithTests));

			const TArray<FString> Union = { TEXT("ContractIdempotentParent") };
			const TMap<FString, FModularTestConfig> NoConfigs;
			const FModularTestResolvedNameCache NoNameCache;
			const FModularTestRunParams NoParams;

			const TArray<FString> FirstPass = FModularTestRunner::AssembleRegisteredParents(Union, Buckets, NoConfigs, NoNameCache, NoParams);
			const TArray<FString> SecondPass = FModularTestRunner::AssembleRegisteredParents(Union, Buckets, NoConfigs, NoNameCache, NoParams);

			TEST_ASSERT_TRUE(TEXT("Two passes over the same input agree"), FirstPass == SecondPass);
			TEST_ASSERT_EQUAL_INT(TEXT("Single seed echoed"), FirstPass.Num(), 1);
		});
	});

	Describe(TEXT("Skip reasons"), [this]()
	{
		It(TEXT("records a reason per companion and a single reset clears every one"), [this]()
		{
			UE::MTF::ResetCompanionSkipReasons();

			UE::MTF::RecordCompanionSkipReason(TEXT("ContractCompanionAlpha"), TEXT("module 'Alpha' is not built into this binary"));
			UE::MTF::RecordCompanionSkipReason(TEXT("ContractCompanionBeta"), TEXT("required plugin 'Beta' is not enabled in this process"));

			const TMap<FString, FString> Recorded = UE::MTF::GetCompanionSkipReasons();
			TEST_ASSERT_EQUAL_INT(TEXT("Both companion reasons recorded"), Recorded.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("Alpha reason returned"), Recorded.FindRef(TEXT("ContractCompanionAlpha")), TEXT("module 'Alpha' is not built into this binary"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Beta reason returned"), Recorded.FindRef(TEXT("ContractCompanionBeta")), TEXT("required plugin 'Beta' is not enabled in this process"));

			UE::MTF::ResetCompanionSkipReasons();
			TEST_ASSERT_TRUE(TEXT("A single reset clears every recorded reason"), UE::MTF::GetCompanionSkipReasons().IsEmpty());
		});
	});
#endif // WITH_MODULAR_TEST_RUNNER
}

void USelfTest_BackendRequirement_Spec::Define()
{
	using namespace UE::MTF::E2E;

	Describe(TEXT("Backend requirement"), [this]()
	{
		It(TEXT("classifies a null or non-E2E suite as having no backend concept"), [this]()
		{
			EMTFBackend RequiredBackend = EMTFBackend::InProcess;

			const FMTFBackendRequirement NullRequirement = ComputeBackendRequirement(nullptr);
			TEST_ASSERT_TRUE(TEXT("Null suite has no backend concept"), NullRequirement.Applicability == EMTFBackendApplicability::NoConcept);
			TEST_ASSERT_FALSE(TEXT("Null suite names no required backend"), NullRequirement.RequiresBackend(RequiredBackend));

			const FMTFBackendRequirement PlainRequirement = ComputeBackendRequirement(GetDefault<UDefaultModularTestSuite>());
			TEST_ASSERT_TRUE(TEXT("Non-E2E suite has no backend concept"), PlainRequirement.Applicability == EMTFBackendApplicability::NoConcept);
			TEST_ASSERT_FALSE(TEXT("Non-E2E suite names no required backend"), PlainRequirement.RequiresBackend(RequiredBackend));
		});

		It(TEXT("classifies an E2E suite without RequireBackend as agnostic"), [this]()
		{
			EMTFBackend RequiredBackend = EMTFBackend::InProcess;

			const FMTFBackendRequirement Requirement = ComputeBackendRequirement(GetDefault<UE2EModularTestSuite>());
			TEST_ASSERT_TRUE(TEXT("E2E suite without RequireBackend is agnostic"), Requirement.Applicability == EMTFBackendApplicability::Agnostic);
			TEST_ASSERT_FALSE(TEXT("Agnostic suite names no required backend"), Requirement.RequiresBackend(RequiredBackend));
		});

		It(TEXT("classifies an E2E suite with RequireBackend as requiring that backend"), [this]()
		{
			EMTFBackend RequiredBackend = EMTFBackend::MultiProcess;

			const FMTFBackendRequirement Requirement = ComputeBackendRequirement(GetDefault<UMTFAcc_Suite_InProcessOnly>());
			TEST_ASSERT_TRUE(TEXT("E2E suite with RequireBackend requires a backend"), Requirement.Applicability == EMTFBackendApplicability::Requires);
			TEST_REQUIRE_TRUE(TEXT("Required backend is named"), Requirement.RequiresBackend(RequiredBackend));

			TEST_ASSERT_TRUE(TEXT("Required backend is InProcess"), RequiredBackend == EMTFBackend::InProcess);
		});
	});

	Describe(TEXT("Rendering requirement"), [this]()
	{
		It(TEXT("classifies a null or non-E2E suite as needing no renderer"), [this]()
		{
			TEST_ASSERT_FALSE(TEXT("Null suite needs no renderer"), DoesSuiteRequireRendering(nullptr));
			TEST_ASSERT_FALSE(TEXT("Non-E2E suite needs no renderer"), DoesSuiteRequireRendering(GetDefault<UDefaultModularTestSuite>()));
		});

		It(TEXT("classifies an E2E suite whose roles never call WithRendering as needing no renderer"), [this]()
		{
			TEST_ASSERT_FALSE(TEXT("Default E2E topology needs no renderer"), DoesSuiteRequireRendering(GetDefault<UE2EModularTestSuite>()));
			TEST_ASSERT_FALSE(TEXT("A backend-constrained topology still needs no renderer"), DoesSuiteRequireRendering(GetDefault<UMTFAcc_Suite_InProcessOnly>()));
		});

		It(TEXT("classifies an E2E suite declaring a rendering role as needing a renderer"), [this]()
		{
			TEST_ASSERT_TRUE(TEXT("A WithRendering role makes the suite need a renderer"), DoesSuiteRequireRendering(GetDefault<UMTFAcc_RenderingWorkerSuite>()));
		});
	});
}

#if !UE_BUILD_SHIPPING
namespace
{
	// Unity builds merge this file with other test sources; the name must stay unique across the module, not just this translation unit.
	bool WireSendLogContains(const UE::MTF::E2E::FMTFE2EWarmPool& Pool, FName Kind, const FMessageAddress& Target)
	{
		for (const UE::MTF::E2E::FMTFWireSendRecord& Record : Pool.GetWireSendLog())
		{
			if (Record.Kind == Kind && Record.Target == Target)
			{
				return true;
			}
		}

		return false;
	}
}
#endif

void UMTFInitReadiness_RoleGateDecisionTable::RunTest_Implementation(UModularTestSuite* Suite)
{
	using namespace UE::MTF::E2E;

	FMTFRoleInitReadinessInputs ConfiguredAndSettled;
	ConfiguredAndSettled.bWireReportsConfigured = true;
	ConfiguredAndSettled.bClaimedSlotRecycling = false;

	TEST_ASSERT_TRUE(TEXT("configured slot clear of recycle is ready"), IsRoleReadyForInit(ConfiguredAndSettled));

	FMTFRoleInitReadinessInputs ConfiguredWhileRecycling = ConfiguredAndSettled;
	ConfiguredWhileRecycling.bClaimedSlotRecycling = true;

	TEST_ASSERT_FALSE(TEXT("configured flag published while the claimed slot recycles is not ready"), IsRoleReadyForInit(ConfiguredWhileRecycling));

	FMTFRoleInitReadinessInputs UnconfiguredAndSettled;
	UnconfiguredAndSettled.bWireReportsConfigured = false;
	UnconfiguredAndSettled.bClaimedSlotRecycling = false;

	TEST_ASSERT_FALSE(TEXT("unconfigured slot clear of recycle is not ready"), IsRoleReadyForInit(UnconfiguredAndSettled));

	FMTFRoleInitReadinessInputs UnconfiguredWhileRecycling;
	UnconfiguredWhileRecycling.bWireReportsConfigured = false;
	UnconfiguredWhileRecycling.bClaimedSlotRecycling = true;

	TEST_ASSERT_FALSE(TEXT("unconfigured recycling slot is not ready"), IsRoleReadyForInit(UnconfiguredWhileRecycling));

	TEST_ASSERT_FALSE(TEXT("default unknown inputs are not ready"), IsRoleReadyForInit(FMTFRoleInitReadinessInputs()));
}

void UMTFInitReadiness_ClientConnectRetryDecisionTable::RunTest_Implementation(UModularTestSuite* Suite)
{
	using namespace UE::MTF::E2E;

	FMTFClientConnectRetryInputs AllClear;
	AllClear.bFrameworkDrivesConnect = true;
	AllClear.bConnectDispatched = true;
	AllClear.bClientEverConnected = false;
	AllClear.bHasRecordedAttempt = true;
	AllClear.SecondsSinceLastAttempt = 20.0;
	AllClear.RetryIntervalSeconds = 15.0;
	AllClear.bServerSettled = true;
	AllClear.bHasServerListenAddress = true;
	AllClear.RetriesUsed = 0;
	AllClear.MaxRetries = 20;
	AllClear.bTimeoutsSuppressed = false;

	TEST_ASSERT_EQUAL_INT(TEXT("all gates clear redispatches"), static_cast<int32>(DecideClientConnectRetry(AllClear)), static_cast<int32>(EMTFClientConnectRetry::Redispatch));
	TEST_ASSERT_EQUAL_INT(TEXT("default unknown inputs wait"), static_cast<int32>(DecideClientConnectRetry(FMTFClientConnectRetryInputs())), static_cast<int32>(EMTFClientConnectRetry::Wait));

	FMTFClientConnectRetryInputs SuiteDrivesConnect = AllClear;
	SuiteDrivesConnect.bFrameworkDrivesConnect = false;
	TEST_ASSERT_EQUAL_INT(TEXT("suite-driven connect never retries"), static_cast<int32>(DecideClientConnectRetry(SuiteDrivesConnect)), static_cast<int32>(EMTFClientConnectRetry::Wait));

	FMTFClientConnectRetryInputs NotDispatched = AllClear;
	NotDispatched.bConnectDispatched = false;
	TEST_ASSERT_EQUAL_INT(TEXT("no connect dispatched yet waits"), static_cast<int32>(DecideClientConnectRetry(NotDispatched)), static_cast<int32>(EMTFClientConnectRetry::Wait));

	FMTFClientConnectRetryInputs AlreadyConnected = AllClear;
	AlreadyConnected.bClientEverConnected = true;
	TEST_ASSERT_EQUAL_INT(TEXT("client that already connected waits"), static_cast<int32>(DecideClientConnectRetry(AlreadyConnected)), static_cast<int32>(EMTFClientConnectRetry::Wait));

	FMTFClientConnectRetryInputs FirstCallAfterDispatch = AllClear;
	FirstCallAfterDispatch.bHasRecordedAttempt = false;
	FirstCallAfterDispatch.SecondsSinceLastAttempt = 987654.0;
	TEST_ASSERT_EQUAL_INT(TEXT("first call with no recorded attempt waits"), static_cast<int32>(DecideClientConnectRetry(FirstCallAfterDispatch)), static_cast<int32>(EMTFClientConnectRetry::Wait));

	FMTFClientConnectRetryInputs IntervalNotElapsed = AllClear;
	IntervalNotElapsed.SecondsSinceLastAttempt = 1.0;
	TEST_ASSERT_EQUAL_INT(TEXT("retry interval not elapsed waits"), static_cast<int32>(DecideClientConnectRetry(IntervalNotElapsed)), static_cast<int32>(EMTFClientConnectRetry::Wait));

	FMTFClientConnectRetryInputs ServerUnsettled = AllClear;
	ServerUnsettled.bServerSettled = false;
	TEST_ASSERT_EQUAL_INT(TEXT("unsettled server waits"), static_cast<int32>(DecideClientConnectRetry(ServerUnsettled)), static_cast<int32>(EMTFClientConnectRetry::Wait));

	FMTFClientConnectRetryInputs NoListenAddress = AllClear;
	NoListenAddress.bHasServerListenAddress = false;
	TEST_ASSERT_EQUAL_INT(TEXT("unknown server listen address waits"), static_cast<int32>(DecideClientConnectRetry(NoListenAddress)), static_cast<int32>(EMTFClientConnectRetry::Wait));

	FMTFClientConnectRetryInputs Exhausted = AllClear;
	Exhausted.RetriesUsed = 20;
	TEST_ASSERT_EQUAL_INT(TEXT("exhausted retries against a settled server fails"), static_cast<int32>(DecideClientConnectRetry(Exhausted)), static_cast<int32>(EMTFClientConnectRetry::Fail));

	FMTFClientConnectRetryInputs LastRetry = AllClear;
	LastRetry.RetriesUsed = 19;
	TEST_ASSERT_EQUAL_INT(TEXT("final retry still redispatches"), static_cast<int32>(DecideClientConnectRetry(LastRetry)), static_cast<int32>(EMTFClientConnectRetry::Redispatch));

	FMTFClientConnectRetryInputs ExhaustedUnsettled = AllClear;
	ExhaustedUnsettled.RetriesUsed = 20;
	ExhaustedUnsettled.bServerSettled = false;
	TEST_ASSERT_EQUAL_INT(TEXT("exhaustion against an unsettled server waits instead of failing"), static_cast<int32>(DecideClientConnectRetry(ExhaustedUnsettled)), static_cast<int32>(EMTFClientConnectRetry::Wait));

	FMTFClientConnectRetryInputs ExhaustedSuppressed = AllClear;
	ExhaustedSuppressed.RetriesUsed = 20;
	ExhaustedSuppressed.bTimeoutsSuppressed = true;
	TEST_ASSERT_EQUAL_INT(TEXT("suppressed timeouts keep redispatching past exhaustion"), static_cast<int32>(DecideClientConnectRetry(ExhaustedSuppressed)), static_cast<int32>(EMTFClientConnectRetry::Redispatch));
}

void UMTFInitReadiness_ClaimedSlotRecycleScope::RunTest_Implementation(UModularTestSuite* Suite)
{
#if !UE_BUILD_SHIPPING
	using namespace UE::MTF::E2E;

	// Mirrors the internal NAME_Server / ClientRoleName constants, which live in a private header.
	const FName ServerRole(TEXT("Server"));
	const FName BaselineClientRole(TEXT("Client0"));
	const FName AdditionalClientRole(TEXT("Client1"));

	// Private session guid: a pool on the process-wide one would have its configured / connected / advertisement caches overwritten mid-test by real workers publishing every 0.5s.
	FMTFE2EWarmPool Pool(FGuid::NewGuid());
	const FGuid SuiteGuid = FGuid::NewGuid();

	Pool.AdoptAdvertisedWorker(ServerRole, FMessageAddress::NewAddress(), EWorkerLifetime::Borrowed, SuiteGuid);
	Pool.AdoptAdvertisedWorker(BaselineClientRole, FMessageAddress::NewAddress(), EWorkerLifetime::Borrowed, SuiteGuid);
	Pool.AdoptAdvertisedWorker(AdditionalClientRole, FMessageAddress::NewAddress(), EWorkerLifetime::Borrowed, SuiteGuid);

	int32 ClaimedServers = 0;
	TArray<bool> ClaimedClientIndices;
	TEST_REQUIRE_TRUE(TEXT("TryClaim takes the baseline pair"), Pool.TryClaim(1, 1, SuiteGuid, ClaimedServers, ClaimedClientIndices));

	Pool.SetRoleConfiguredForTest(ServerRole, true);
	Pool.Configure(SuiteGuid, TEXT("/Engine/Maps/Entry?listen"), TMap<FName, TMap<FString, FString>>());

	TEST_REQUIRE_TRUE(TEXT("a still-configured claimed server recycles on Configure"), Pool.IsSlotResetting(ServerRole));
	TEST_ASSERT_TRUE(TEXT("claimed recycling server reads recycling for its own guid family"), Pool.IsClaimedSlotRecycling(ServerRole, SuiteGuid));
	TEST_ASSERT_FALSE(TEXT("claimed idle client does not read recycling"), Pool.IsClaimedSlotRecycling(BaselineClientRole, SuiteGuid));
	TEST_ASSERT_FALSE(TEXT("another suite's guid family does not read this suite's recycling slot"), Pool.IsClaimedSlotRecycling(ServerRole, FGuid::NewGuid()));

	FMessageAddress AdditionalAddr;
	FName AdditionalTag;
	TEST_REQUIRE_TRUE(TEXT("ClaimAdditionalClient takes the spare slot"), Pool.ClaimAdditionalClient(1, AdditionalAddr, AdditionalTag));

	Pool.SetRoleGameNetConnectedForTest(AdditionalClientRole, true);
	Pool.ReleaseAdditionalClientSlots();

	TEST_REQUIRE_TRUE(TEXT("a released additional slot is left disconnecting and unclaimed"), Pool.IsSlotDisconnecting(AdditionalClientRole));
	TEST_ASSERT_FALSE(TEXT("an unclaimed leftover slot never answers the init gate for its RoleTag"), Pool.IsClaimedSlotRecycling(AdditionalClientRole, SuiteGuid));
#endif
}

void UMTFInitReadiness_DisconnectResetRecycle::RunTest_Implementation(UModularTestSuite* Suite)
{
#if !UE_BUILD_SHIPPING
	using namespace UE::MTF::E2E;

	const FName ServerRole(TEXT("Server"));
	const FName ClientRole(TEXT("Client0"));

	// Private session guid: a pool on the process-wide one would have its configured / connected / advertisement caches overwritten mid-test by real workers publishing every 0.5s.
	FMTFE2EWarmPool Pool(FGuid::NewGuid());
	const FGuid SuiteGuid = FGuid::NewGuid();
	const FMessageAddress ClientAddr = FMessageAddress::NewAddress();

	Pool.AdoptAdvertisedWorker(ServerRole, FMessageAddress::NewAddress(), EWorkerLifetime::Borrowed, SuiteGuid);
	Pool.AdoptAdvertisedWorker(ClientRole, ClientAddr, EWorkerLifetime::Borrowed, SuiteGuid);

	int32 ClaimedServers = 0;
	TArray<bool> ClaimedClientIndices;
	TEST_REQUIRE_TRUE(TEXT("TryClaim takes the baseline pair"), Pool.TryClaim(1, 1, SuiteGuid, ClaimedServers, ClaimedClientIndices));

	Pool.SetRoleConfiguredForTest(ClientRole, true);
	Pool.SetRoleGameNetConnectedForTest(ClientRole, true);
	Pool.Configure(SuiteGuid, TEXT("/Engine/Maps/Entry?listen"), TMap<FName, TMap<FString, FString>>());

	TEST_REQUIRE_TRUE(TEXT("a connected client leaves the session before the server travels"), Pool.IsSlotDisconnecting(ClientRole));

	// The init guard aggregates over the server and every baseline client; a disconnecting client must hold it exactly as a resetting server does.
	TEST_ASSERT_TRUE(TEXT("a claimed disconnecting client reads recycling"), Pool.IsClaimedSlotRecycling(ClientRole, SuiteGuid));
	TEST_ASSERT_FALSE(TEXT("the idle server does not read recycling"), Pool.IsClaimedSlotRecycling(ServerRole, SuiteGuid));

	// ProgressSlotImpl advances only on an advertisement stamped after the send; separate the two clocks so the fence is satisfiable.
	FPlatformProcess::Sleep(0.05f);
	Pool.MarkRoleAdvertisedForTest(ClientRole);
	Pool.ProgressClaimedSlot(ClientRole);

	TEST_REQUIRE_TRUE(TEXT("a still-configured slot that left the session is reset before re-Configure"), Pool.IsSlotResetting(ClientRole));
	TEST_ASSERT_FALSE(TEXT("the Disconnecting to Reset edge clears the configured cache like its Configure-time sibling"), Pool.IsRoleConfiguredForTest(ClientRole));

	Pool.ResetWireSendLog();

	FPlatformProcess::Sleep(0.05f);
	Pool.MarkRoleAdvertisedForTest(ClientRole);
	Pool.ProgressClaimedSlot(ClientRole);

	TEST_ASSERT_FALSE(TEXT("a completed reset returns the slot to idle"), Pool.IsSlotResetting(ClientRole));
	TEST_ASSERT_TRUE(TEXT("a completed reset dispatches the deferred Configure"), WireSendLogContains(Pool, TEXT("Configure"), ClientAddr));
#endif
}

void UMTFServerReadiness_GateDecision::RunTest_Implementation(UModularTestSuite* Suite)
{
	using namespace UE::MTF::E2E;

	// A project plugin may already hold the gate in this editor.
	TFunction<bool(const UWorld&)> ProjectGate = SetServerAcceptingClientsGate(nullptr);
	ON_SCOPE_EXIT{ SetServerAcceptingClientsGate(MoveTemp(ProjectGate)); };

	// The test gates ignore their world, so the CDO stands in for one.
	const UWorld& AnyWorld = *GetDefault<UWorld>();

	TEST_ASSERT_TRUE(TEXT("no gate accepts clients"), IsServerAcceptingClients(AnyWorld));

	SetServerAcceptingClientsGate([](const UWorld&) { return false; });
	TEST_ASSERT_FALSE(TEXT("a closed gate holds clients out"), IsServerAcceptingClients(AnyWorld));

	TFunction<bool(const UWorld&)> ClosedGate = SetServerAcceptingClientsGate([](const UWorld&) { return true; });
	TEST_ASSERT_TRUE(TEXT("an open gate accepts clients"), IsServerAcceptingClients(AnyWorld));
	TEST_ASSERT_TRUE(TEXT("setting a gate returns the one it replaced"), ClosedGate && !ClosedGate(AnyWorld));

	SetServerAcceptingClientsGate(nullptr);
	TEST_ASSERT_TRUE(TEXT("clearing the gate accepts clients again"), IsServerAcceptingClients(AnyWorld));
}

void USelfTest_DiscoveryBatch_Spec::Define()
{
#if WITH_MODULAR_TEST_RUNNER
	Describe(TEXT("Content path partitioning"), [this]()
	{
		auto MakeDerivedPaths = []()
		{
			TSet<FTopLevelAssetPath> DerivedPaths;
			DerivedPaths.Add(FTopLevelAssetPath(TEXT("/CompanionA/Tests/BP_One.BP_One_C")));
			DerivedPaths.Add(FTopLevelAssetPath(TEXT("/CompanionA/Deep/Nested/BP_Two.BP_Two_C")));
			DerivedPaths.Add(FTopLevelAssetPath(TEXT("/CompanionB/BP_Three.BP_Three_C")));
			DerivedPaths.Add(FTopLevelAssetPath(TEXT("/CompanionB.BP_Root_C")));
			DerivedPaths.Add(FTopLevelAssetPath(TEXT("/Script/SomeTestModule.USomeNativeTest")));
			DerivedPaths.Add(FTopLevelAssetPath(TEXT("/CompanionAExtra/BP_Decoy.BP_Decoy_C")));

			return DerivedPaths;
		};

		It(TEXT("gives each companion only the classes under its own content root"), [this, MakeDerivedPaths]()
		{
			const TSet<FTopLevelAssetPath> DerivedPaths = MakeDerivedPaths();

			TArray<FTopLevelAssetPath> MatchesA;
			FModularTestDiscovery::FilterClassPathsForContentPath(DerivedPaths, TEXTVIEW("/CompanionA"), MatchesA);

			TArray<FTopLevelAssetPath> MatchesB;
			FModularTestDiscovery::FilterClassPathsForContentPath(DerivedPaths, TEXTVIEW("/CompanionB"), MatchesB);

			TEST_ASSERT_EQUAL_INT(TEXT("CompanionA keeps both of its classes"), MatchesA.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("CompanionA nested class matched"), MatchesA.Contains(FTopLevelAssetPath(TEXT("/CompanionA/Deep/Nested/BP_Two.BP_Two_C"))));
			TEST_ASSERT_EQUAL_INT(TEXT("CompanionB keeps its subpath class and its root-package class"), MatchesB.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("CompanionB root-package class matched"), MatchesB.Contains(FTopLevelAssetPath(TEXT("/CompanionB.BP_Root_C"))));
		});

		It(TEXT("skips script packages"), [this, MakeDerivedPaths]()
		{
			const TSet<FTopLevelAssetPath> DerivedPaths = MakeDerivedPaths();

			TArray<FTopLevelAssetPath> Matches;
			FModularTestDiscovery::FilterClassPathsForContentPath(DerivedPaths, TEXTVIEW("/Script"), Matches);

			TEST_ASSERT_TRUE(TEXT("No native class leaked through the content filter"), Matches.IsEmpty());
		});

		It(TEXT("rejects a longer companion name that shares a prefix"), [this, MakeDerivedPaths]()
		{
			const TSet<FTopLevelAssetPath> DerivedPaths = MakeDerivedPaths();

			TArray<FTopLevelAssetPath> Matches;
			FModularTestDiscovery::FilterClassPathsForContentPath(DerivedPaths, TEXTVIEW("/CompanionA"), Matches);

			TEST_ASSERT_FALSE(TEXT("CompanionAExtra decoy excluded from CompanionA"), Matches.Contains(FTopLevelAssetPath(TEXT("/CompanionAExtra/BP_Decoy.BP_Decoy_C"))));
		});
	});

	Describe(TEXT("Derived class query reuse"), [this]()
	{
		It(TEXT("queries once for a whole wave of companions at an unchanged class version"), [this]()
		{
			FModularTestContentDiscoveryBatch Batch;
			int32 InvocationCount = 0;

			auto CountingQuery = [&InvocationCount](TSet<FTopLevelAssetPath>& OutPaths)
			{
				++InvocationCount;
				OutPaths.Add(FTopLevelAssetPath(TEXT("/CompanionA/BP_One.BP_One_C")));
			};

			FModularTestDiscovery::RefreshDerivedClassQueryIfStale(Batch, 7, CountingQuery);
			FModularTestDiscovery::RefreshDerivedClassQueryIfStale(Batch, 7, CountingQuery);
			FModularTestDiscovery::RefreshDerivedClassQueryIfStale(Batch, 7, CountingQuery);

			TEST_ASSERT_EQUAL_INT(TEXT("Three companions cost one query"), InvocationCount, 1);
			TEST_ASSERT_EQUAL_INT(TEXT("Batch holds the queried class"), Batch.DerivedClassPaths.Num(), 1);
		});

		It(TEXT("re-queries when a class registration bumps the version mid-wave"), [this]()
		{
			FModularTestContentDiscoveryBatch Batch;
			int32 InvocationCount = 0;

			auto FirstQuery = [&InvocationCount](TSet<FTopLevelAssetPath>& OutPaths)
			{
				++InvocationCount;
				OutPaths.Add(FTopLevelAssetPath(TEXT("/CompanionA/BP_Before.BP_Before_C")));
			};

			auto SecondQuery = [&InvocationCount](TSet<FTopLevelAssetPath>& OutPaths)
			{
				++InvocationCount;
				OutPaths.Add(FTopLevelAssetPath(TEXT("/CompanionA/BP_After.BP_After_C")));
			};

			FModularTestDiscovery::RefreshDerivedClassQueryIfStale(Batch, 7, FirstQuery);
			FModularTestDiscovery::RefreshDerivedClassQueryIfStale(Batch, 8, SecondQuery);

			TEST_ASSERT_EQUAL_INT(TEXT("Version bump forced a second query"), InvocationCount, 2);
			TEST_ASSERT_EQUAL_INT(TEXT("Re-query replaced the previous result"), Batch.DerivedClassPaths.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("Newly registered class visible"), Batch.DerivedClassPaths.Contains(FTopLevelAssetPath(TEXT("/CompanionA/BP_After.BP_After_C"))));
		});

		It(TEXT("treats a zero class version as a real version once queried"), [this]()
		{
			FModularTestContentDiscoveryBatch Batch;
			int32 InvocationCount = 0;

			auto CountingQuery = [&InvocationCount](TSet<FTopLevelAssetPath>& OutPaths)
			{
				++InvocationCount;
				OutPaths.Add(FTopLevelAssetPath(TEXT("/CompanionA/BP_One.BP_One_C")));
			};

			FModularTestDiscovery::RefreshDerivedClassQueryIfStale(Batch, 0, CountingQuery);
			FModularTestDiscovery::RefreshDerivedClassQueryIfStale(Batch, 0, CountingQuery);

			TEST_ASSERT_EQUAL_INT(TEXT("Second call at version zero reused the batch"), InvocationCount, 1);
		});
	});
#endif // WITH_MODULAR_TEST_RUNNER
}
