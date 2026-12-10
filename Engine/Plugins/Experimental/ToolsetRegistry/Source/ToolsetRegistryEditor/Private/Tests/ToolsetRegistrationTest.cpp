// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/ToolsetRegistrationTest.h"

#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Features/IModularFeatures.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/CString.h"
#include "Misc/ScopeExit.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UObjectGlobals.h"

#include "ToolsetCore/ToolsetRegistrar.h"
#include "ToolsetCore/ToolsetRegistration.h"
#include "ToolsetCore/WorldContextResolver.h"
#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "ToolsetRegistry/UToolsetRegistry.h"
#include "Tests/InterfaceToolsetTest.h"
#include "Tests/ToolsetRegistryTestFlags.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ToolsetRegistrationTest)

// Outside the automation guard because UHT emits the exec thunks and vtable entries for these
// members in every configuration. Compiling the bodies out leaves the references with nothing to
// resolve against wherever WITH_DEV_AUTOMATION_TESTS is 0, such as a cooked Shipping editor.
UObject* UToolsetRegistrationTestSubsystem::ResolveToolDispatchTarget() const
{
	return GEngine ? GEngine->GetEngineSubsystem<UToolsetRegistrationTestSubsystem>() : nullptr;
}

int32 UToolsetRegistrationTestSubsystem::BumpAndRead()
{
	return ++BumpCount;
}

void UToolsetRegistrationTestSubsystem::BeginToolsetRegistration()
{
	Registration = MakeUnique<UE::Toolset::FToolsetRegistration>(GetClass());
}

void UToolsetRegistrationTestSubsystem::EndToolsetRegistration()
{
	Registration.Reset();
}

const TCHAR* const UToolsetRegistrationTestWorldSubsystem::TestWorldNamePrefix =
	TEXT("ToolsetRegistrationTestWorld");

TWeakObjectPtr<UToolsetRegistrationTestWorldSubsystem>
	UToolsetRegistrationTestWorldSubsystem::LiveInstance;

bool UToolsetRegistrationTestWorldSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// Deliberately does not defer to Super: DoesSupportWorldType admits every game, PIE and editor
	// world, and this fixture must exist only in the world its spec makes.
	return Outer && Outer->GetName().StartsWith(TestWorldNamePrefix, ESearchCase::CaseSensitive);
}

void UToolsetRegistrationTestWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// Published before registering, because registration resolves the dispatch target
	// synchronously and the resolver, answering on the class default object, has no other way to
	// reach this instance.
	LiveInstance = this;

	TGuardValue<bool> InitializeScope(bInsideInitialize, true);
	Registration = MakeUnique<UE::Toolset::FToolsetRegistration>(GetClass());
	bInitializeCompleted = true;
}

void UToolsetRegistrationTestWorldSubsystem::Deinitialize()
{
	// Explicit rather than left to ~UToolsetRegistrationTestWorldSubsystem, which runs at garbage
	// collection - long after the world, and this toolset's dispatch target, are gone.
	Registration.Reset();
	LiveInstance = nullptr;

	Super::Deinitialize();
}

UObject* UToolsetRegistrationTestWorldSubsystem::ResolveToolDispatchTarget() const
{
	// This runs on the CDO, so it cannot record what happened by writing through `this`; it goes
	// through the static instead, which is what stops the test that reads these back from
	// passing vacuously.
	UToolsetRegistrationTestWorldSubsystem* Instance = LiveInstance.Get();
	if (Instance && Instance->bInsideInitialize)
	{
		++Instance->ResolveCountDuringInitialize;
		Instance->BumpCountSeenDuringInitialize = Instance->BumpCount;
		Instance->InitializeCompletedSeenDuringInitialize = Instance->bInitializeCompleted ? 1 : 0;
	}
	return Instance;
}

int32 UToolsetRegistrationTestWorldSubsystem::BumpAndRead()
{
	return ++BumpCount;
}

const TCHAR* const UToolsetRegistrationTestWorldPatternSubsystem::TestWorldNamePrefix =
	TEXT("ToolsetRegistrationPatternWorld");

TWeakObjectPtr<UWorld> UToolsetRegistrationTestWorldPatternSubsystem::DesignatedWorld;

bool UToolsetRegistrationTestWorldPatternSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return Outer && Outer->GetName().StartsWith(TestWorldNamePrefix, ESearchCase::CaseSensitive);
}

UObject* UToolsetRegistrationTestWorldPatternSubsystem::ResolveToolDispatchTarget() const
{
	UWorld* World = DesignatedWorld.Get();
	return World ? World->GetSubsystem<UToolsetRegistrationTestWorldPatternSubsystem>() : nullptr;
}

int32 UToolsetRegistrationTestWorldPatternSubsystem::BumpAndRead()
{
	return ++BumpCount;
}

#if WITH_DEV_AUTOMATION_TESTS

// What GetToolsetClassName renders for a class in /Script/ToolsetRegistryEditor: "<Module>.<Class>"
// with UClass::GetName having already dropped the U prefix. Spelled out rather than computed
// because FFunctionLibraryToolset lives in ToolsetRegistry/Private and is unreachable from here.
static const TCHAR* const RegistrationTestSubsystemName =
	TEXT("ToolsetRegistryEditor.ToolsetRegistrationTestSubsystem");
static const TCHAR* const RegistrationTestWorldSubsystemName =
	TEXT("ToolsetRegistryEditor.ToolsetRegistrationTestWorldSubsystem");
static const TCHAR* const RegistrationTestWorldPatternSubsystemName =
	TEXT("ToolsetRegistryEditor.ToolsetRegistrationTestWorldPatternSubsystem");

// Standalone worlds, deliberately not announced to the engine: nothing outside the spec should be
// able to see or tick them, and the fixture's own gate keys off the name these build.
static UWorld* MakePatternWorld()
{
	const FName WorldName = MakeUniqueObjectName(nullptr, UWorld::StaticClass(),
		FName(UToolsetRegistrationTestWorldPatternSubsystem::TestWorldNamePrefix),
		EUniqueObjectNameOptions::GloballyUnique);

	UWorld* World = UWorld::CreateWorld(
		EWorldType::Game, /*bInformEngineOfWorld*/ false, WorldName);
	if (World)
	{
		World->AddToRoot();
	}
	return World;
}

static void DestroyPatternWorld(UWorld* World)
{
	if (World)
	{
		World->RemoveFromRoot();
		World->DestroyWorld(/*bInformEngineOfWorld*/ false);
	}
}

BEGIN_DEFINE_SPEC(FToolsetRegistrarSpec, "AIAssistant.ToolsetRegistry.ToolsetRegistration",
	ToolsetRegistryTest::Flags)
END_DEFINE_SPEC(FToolsetRegistrarSpec)

void FToolsetRegistrarSpec::Define()
{
	Describe(TEXT("The toolset registrar feature"), [this]()
	{
		It(TEXT("is available while the registry plugin is loaded."), [this]()
		{
			TestTrue("Available", IModularFeatures::Get().IsModularFeatureAvailable(
				UE::Toolset::IToolsetRegistrar::ModularFeatureName));
		});

		It(TEXT("registers when a registrar appears after construction."), [this]()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			const FName FeatureName = UE::Toolset::IToolsetRegistrar::ModularFeatureName;

			// GetModularFeature returns the first implementation, so a fake cannot coexist with
			// the real one. Borrow the real registrar instead, and put it back unconditionally:
			// leaving it unregistered would break every later test in this process.
			IModularFeature* Real = Features.GetModularFeatureImplementation(FeatureName, 0);
			if (!TestNotNull("RealRegistrar", Real))
			{
				return;
			}
			Features.UnregisterModularFeature(FeatureName, Real);
			ON_SCOPE_EXIT
			{
				if (!Features.IsModularFeatureAvailable(FeatureName))
				{
					Features.RegisterModularFeature(FeatureName, Real);
				}
			};

			UE::Toolset::FToolsetRegistration Registration(UInterfaceOnlyToolset::StaticClass());
			TestFalse("NotYetRegistered", UToolsetRegistry::IsToolsetClassRegistered(
				UInterfaceOnlyToolset::StaticClass()));

			Features.RegisterModularFeature(FeatureName, Real);
			TestTrue("RegisteredOnArrival", UToolsetRegistry::IsToolsetClassRegistered(
				UInterfaceOnlyToolset::StaticClass()));

			UToolsetRegistry::UnregisterToolsetClass(UInterfaceOnlyToolset::StaticClass());
		});

		It(TEXT("registers immediately when a registrar is already present."), [this]()
		{
			UE::Toolset::FToolsetRegistration Registration(UInterfaceOnlyToolset::StaticClass());
			TestTrue("Registered", UToolsetRegistry::IsToolsetClassRegistered(
				UInterfaceOnlyToolset::StaticClass()));
		});

		It(TEXT("unregisters on destruction."), [this]()
		{
			{
				UE::Toolset::FToolsetRegistration Registration(
					UInterfaceOnlyToolset::StaticClass());
				TestTrue("RegisteredInScope", UToolsetRegistry::IsToolsetClassRegistered(
					UInterfaceOnlyToolset::StaticClass()));
			}
			TestFalse("UnregisteredAfterScope", UToolsetRegistry::IsToolsetClassRegistered(
				UInterfaceOnlyToolset::StaticClass()));
		});

		It(TEXT("drops its claim when the registrar goes away, and re-registers when one returns."),
			[this]()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			const FName FeatureName = UE::Toolset::IToolsetRegistrar::ModularFeatureName;
			UClass* const ProviderClass = UInterfaceOnlyToolset::StaticClass();

			IModularFeature* Real = Features.GetModularFeatureImplementation(FeatureName, 0);
			if (!TestNotNull("RealRegistrar", Real))
			{
				return;
			}

			UE::Toolset::FToolsetRegistration Registration(ProviderClass);
			ON_SCOPE_EXIT
			{
				if (!Features.IsModularFeatureAvailable(FeatureName))
				{
					Features.RegisterModularFeature(FeatureName, Real);
				}
				UToolsetRegistry::UnregisterToolsetClass(ProviderClass);
			};
			TestTrue("RegisteredFirst",
				UToolsetRegistry::IsToolsetClassRegistered(ProviderClass));

			// Take the registrar away, then clear the registry entry by hand. The helper cannot
			// clear it itself with no registrar left to call, and that is exactly the behaviour
			// under test: it must drop its claim rather than assume it is still registered.
			Features.UnregisterModularFeature(FeatureName, Real);
			UToolsetRegistry::UnregisterToolsetClass(ProviderClass);
			TestFalse("ClearedWhileAbsent",
				UToolsetRegistry::IsToolsetClassRegistered(ProviderClass));

			// A returning registrar must re-register, which can only happen if the claim was
			// dropped. Leave bRegistered set and Register() early-returns and this fails.
			Features.RegisterModularFeature(FeatureName, Real);
			TestTrue("ReRegisteredOnReturn",
				UToolsetRegistry::IsToolsetClassRegistered(ProviderClass));
		});

		It(TEXT("does nothing when no registrar ever appears."), [this]()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			const FName FeatureName = UE::Toolset::IToolsetRegistrar::ModularFeatureName;

			IModularFeature* Real = Features.GetModularFeatureImplementation(FeatureName, 0);
			if (!TestNotNull("RealRegistrar", Real))
			{
				return;
			}
			Features.UnregisterModularFeature(FeatureName, Real);
			ON_SCOPE_EXIT
			{
				if (!Features.IsModularFeatureAvailable(FeatureName))
				{
					Features.RegisterModularFeature(FeatureName, Real);
				}
			};

			{
				UE::Toolset::FToolsetRegistration Registration(
					UInterfaceOnlyToolset::StaticClass());
			}
			TestFalse("NeverRegistered", UToolsetRegistry::IsToolsetClassRegistered(
				UInterfaceOnlyToolset::StaticClass()));
		});

		It(TEXT("refuses a class that does not implement the interface."), [this]()
		{
			AddExpectedError(TEXT("does not implement IToolsetProvider"),
				EAutomationExpectedErrorFlags::Contains, 1);
			UE::Toolset::FToolsetRegistration Registration(UObject::StaticClass());
			TestFalse("NotRegistered",
				UToolsetRegistry::IsToolsetRegistered(TEXT("CoreUObject.Object")));
		});

		It(TEXT("refuses a class that declares the interface in Blueprint only."), [this]()
		{
			// Built here rather than shipped as an asset: a transient Blueprint keeps the case
			// self-contained, so it does not depend on a project's content or put test content
			// in the plugin. The unique name matters - a fixed one collides on a second run in
			// the same editor.
			const FName BlueprintName = MakeUniqueObjectName(
				GetTransientPackage(), UBlueprint::StaticClass(), TEXT("ToolsetProviderBPOnly"));
			UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(
				UObject::StaticClass(), GetTransientPackage(), BlueprintName,
				BPTYPE_Normal, UBlueprint::StaticClass(),
				UBlueprintGeneratedClass::StaticClass());
			if (!TestNotNull("Blueprint", Blueprint))
			{
				return;
			}

			FBlueprintEditorUtils::ImplementNewInterface(
				Blueprint, UToolsetProvider::StaticClass()->GetClassPathName());
			FKismetEditorUtilities::CompileBlueprint(Blueprint);

			UClass* BlueprintOnly = Blueprint->GeneratedClass;
			if (!TestNotNull("GeneratedClass", BlueprintOnly))
			{
				return;
			}

			// Both halves of the gate's premise, so a fixture that stopped being Blueprint-only
			// fails here rather than silently making the case vacuous.
			TestTrue("ImplementsInterface",
				BlueprintOnly->ImplementsInterface(UToolsetProvider::StaticClass()));
			TestNull("NoNativeInterface",
				Cast<IToolsetProvider>(BlueprintOnly->GetDefaultObject()));

			AddExpectedError(TEXT("declares IToolsetProvider in Blueprint only"),
				EAutomationExpectedErrorFlags::Contains, 1);
			UToolsetRegistry::RegisterToolsetClass(BlueprintOnly);
			TestFalse("NotRegistered",
				UToolsetRegistry::IsToolsetClassRegistered(BlueprintOnly));
		});

		It(TEXT("does not claim registration when the registrar declines the class."), [this]()
		{
			AddExpectedError(TEXT("does not opt into instance dispatch"),
				EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedMessage(TEXT("invalid tool list"), ELogVerbosity::Warning,
				EAutomationExpectedMessageFlags::Contains, 1);

			// Unlike the case above, this one reaches the registrar and is refused there.
			UE::Toolset::FToolsetRegistration Registration(UBadNonStaticToolset::StaticClass());

			TestFalse("RegistryRefused", UToolsetRegistry::IsToolsetClassRegistered(
				UBadNonStaticToolset::StaticClass()));
			TestFalse("ClaimAgrees", Registration.IsRegistered());
		});
	});

	Describe(TEXT("A subsystem toolset provider"), [this]()
	{
		It(TEXT("dispatches a non-static tool to the live subsystem, not the CDO."), [this]()
		{
			UToolsetRegistrationTestSubsystem* Subsystem =
				GEngine->GetEngineSubsystem<UToolsetRegistrationTestSubsystem>();
			if (!TestNotNull("Subsystem", Subsystem))
			{
				return;
			}

			Subsystem->BumpCount = 0;
			Subsystem->BeginToolsetRegistration();
			ON_SCOPE_EXIT
			{
				Subsystem->EndToolsetRegistration();
				Subsystem->BumpCount = 0;
			};

			TestTrue("Registered", UToolsetRegistry::IsToolsetClassRegistered(
				UToolsetRegistrationTestSubsystem::StaticClass()));

			UAsyncFunctionResultString* Result = UToolsetRegistry::ExecuteTool(
				RegistrationTestSubsystemName, TEXT("BumpAndRead"), TEXT("{}"));

			// BumpAndRead returns int32, not a UAsyncFunctionResult, so the whole path resolves
			// inline. Asserting that here turns a regression to an async path into a clear failure
			// rather than a confusing bump count of 0.
			TestTrue("CompletedInline", Result->bIsComplete);
			TestEqual(TEXT("Succeeded"), Result->Error, FString());
			TestEqual(TEXT("InstanceBumped"), Subsystem->BumpCount, 1);
			TestEqual(TEXT("CdoUntouched"),
				GetDefault<UToolsetRegistrationTestSubsystem>()->BumpCount, 0);
		});
	});

	Describe(TEXT("A world subsystem toolset provider"), [this]()
	{
		It(TEXT("registers from its own Initialize, resolving against a half-built instance."),
			[this]()
		{
			UClass* const ProviderClass = UToolsetRegistrationTestWorldSubsystem::StaticClass();
			const FName WorldName = MakeUniqueObjectName(nullptr, UWorld::StaticClass(),
				FName(UToolsetRegistrationTestWorldSubsystem::TestWorldNamePrefix),
				EUniqueObjectNameOptions::GloballyUnique);

			UWorld* World = UWorld::CreateWorld(
				EWorldType::Game, /*bInformEngineOfWorld*/ false, WorldName);
			if (!TestNotNull("World", World))
			{
				return;
			}
			check(World);
			World->AddToRoot();

			// Guards the failure paths below; the success path tears the world down by hand so it
			// can assert on what teardown unregistered.
			ON_SCOPE_EXIT
			{
				if (World)
				{
					World->RemoveFromRoot();
					World->DestroyWorld(/*bInformEngineOfWorld*/ false);
				}
			};

			UToolsetRegistrationTestWorldSubsystem* Subsystem =
				World->GetSubsystem<UToolsetRegistrationTestWorldSubsystem>();
			if (!TestNotNull("Subsystem", Subsystem))
			{
				return;
			}

			TestTrue("RegisteredDuringInitialize",
				UToolsetRegistry::IsToolsetClassRegistered(ProviderClass));

			// The claim this case exists for: registration resolved the dispatch target while
			// Initialize was still on the stack, what it reached there was the live instance with
			// its state already readable, and that instance had not yet run past the registration
			// call. Without these, the case would still pass if ResolveToolDispatchTarget were
			// never called at all.
			TestEqual(TEXT("ResolverReenteredInitialize"),
				Subsystem->ResolveCountDuringInitialize, 1);
			TestEqual(TEXT("InstanceStateWasReadable"),
				Subsystem->BumpCountSeenDuringInitialize, 0);
			TestEqual(TEXT("InstanceWasStillInitializing"),
				Subsystem->InitializeCompletedSeenDuringInitialize, 0);

			UAsyncFunctionResultString* Result = UToolsetRegistry::ExecuteTool(
				RegistrationTestWorldSubsystemName, TEXT("BumpAndRead"), TEXT("{}"));

			// BumpAndRead returns int32, not a UAsyncFunctionResult, so the whole path resolves
			// inline. Asserting that here turns a regression to an async path into a clear failure
			// rather than a confusing bump count of 0.
			TestTrue("CompletedInline", Result->bIsComplete);
			TestEqual(TEXT("Succeeded"), Result->Error, FString());
			TestEqual(TEXT("InstanceBumped"), Subsystem->BumpCount, 1);
			TestEqual(TEXT("CdoUntouched"),
				GetDefault<UToolsetRegistrationTestWorldSubsystem>()->BumpCount, 0);

			World->RemoveFromRoot();
			World->DestroyWorld(/*bInformEngineOfWorld*/ false);
			World = nullptr;

			TestFalse("UnregisteredWithTheWorld",
				UToolsetRegistry::IsToolsetClassRegistered(ProviderClass));
		});
	});

	Describe(TEXT("A world subsystem toolset registered by its module"), [this]()
	{
		It(TEXT("dispatches to the designated world's instance, not the CDO."), [this]()
		{
			UClass* const ProviderClass =
				UToolsetRegistrationTestWorldPatternSubsystem::StaticClass();
			UE::Toolset::FToolsetRegistration Registration(ProviderClass);
			UToolsetRegistrationTestWorldPatternSubsystem::DesignatedWorld = nullptr;
			ON_SCOPE_EXIT
			{
				UToolsetRegistrationTestWorldPatternSubsystem::DesignatedWorld = nullptr;
			};

			UWorld* World = MakePatternWorld();
			if (!TestNotNull("World", World))
			{
				return;
			}
			ON_SCOPE_EXIT
			{
				DestroyPatternWorld(World);
			};
			UToolsetRegistrationTestWorldPatternSubsystem::DesignatedWorld = World;

			UToolsetRegistrationTestWorldPatternSubsystem* Subsystem =
				World->GetSubsystem<UToolsetRegistrationTestWorldPatternSubsystem>();
			if (!TestNotNull("Subsystem", Subsystem))
			{
				return;
			}

			UAsyncFunctionResultString* Result = UToolsetRegistry::ExecuteTool(
				RegistrationTestWorldPatternSubsystemName, TEXT("BumpAndRead"), TEXT("{}"));

			TestTrue("CompletedInline", Result->bIsComplete);
			TestEqual(TEXT("Succeeded"), Result->Error, FString());
			TestEqual(TEXT("InstanceBumped"), Subsystem->BumpCount, 1);
			TestEqual(TEXT("CdoUntouched"),
				GetDefault<UToolsetRegistrationTestWorldPatternSubsystem>()->BumpCount, 0);
		});

		It(TEXT("outlives one world and rebinds to the next, without re-registering."), [this]()
		{
			UClass* const ProviderClass =
				UToolsetRegistrationTestWorldPatternSubsystem::StaticClass();
			UE::Toolset::FToolsetRegistration Registration(ProviderClass);
			ON_SCOPE_EXIT
			{
				UToolsetRegistrationTestWorldPatternSubsystem::DesignatedWorld = nullptr;
			};

			UWorld* FirstWorld = MakePatternWorld();
			if (!TestNotNull("FirstWorld", FirstWorld))
			{
				return;
			}
			UToolsetRegistrationTestWorldPatternSubsystem::DesignatedWorld = FirstWorld;
			UToolsetRegistrationTestWorldPatternSubsystem* FirstSubsystem =
				FirstWorld->GetSubsystem<UToolsetRegistrationTestWorldPatternSubsystem>();
			if (!TestNotNull("FirstSubsystem", FirstSubsystem))
			{
				DestroyPatternWorld(FirstWorld);
				return;
			}

			UAsyncFunctionResultString* FirstResult = UToolsetRegistry::ExecuteTool(
				RegistrationTestWorldPatternSubsystemName, TEXT("BumpAndRead"), TEXT("{}"));
			TestEqual(TEXT("FirstSucceeded"), FirstResult->Error, FString());
			TestEqual(TEXT("FirstWorldBumped"), FirstSubsystem->BumpCount, 1);

			// The claim: registration belongs to this object, not to any world, so losing the world
			// tools were bound to costs the toolset nothing.
			DestroyPatternWorld(FirstWorld);
			TestTrue("StillRegisteredAfterWorldDied",
				UToolsetRegistry::IsToolsetClassRegistered(ProviderClass));

			UWorld* SecondWorld = MakePatternWorld();
			if (!TestNotNull("SecondWorld", SecondWorld))
			{
				return;
			}
			ON_SCOPE_EXIT
			{
				DestroyPatternWorld(SecondWorld);
			};
			UToolsetRegistrationTestWorldPatternSubsystem::DesignatedWorld = SecondWorld;

			UToolsetRegistrationTestWorldPatternSubsystem* SecondSubsystem =
				SecondWorld->GetSubsystem<UToolsetRegistrationTestWorldPatternSubsystem>();
			if (!TestNotNull("SecondSubsystem", SecondSubsystem))
			{
				return;
			}

			UAsyncFunctionResultString* SecondResult = UToolsetRegistry::ExecuteTool(
				RegistrationTestWorldPatternSubsystemName, TEXT("BumpAndRead"), TEXT("{}"));

			// A rebind that failed would keep dispatching at the dead first instance and this would
			// read 0, so the count is what proves the identity check drove a fresh bind.
			TestEqual(TEXT("SecondSucceeded"), SecondResult->Error, FString());
			TestEqual(TEXT("SecondWorldBumped"), SecondSubsystem->BumpCount, 1);
		});
	});

	Describe(TEXT("The world a tool dispatches against"), [this]()
	{
		It(TEXT("fails the call with a diagnostic when no world is in play."), [this]()
		{
			UClass* const ProviderClass =
				UToolsetRegistrationTestWorldPatternSubsystem::StaticClass();
			UToolsetRegistrationTestWorldPatternSubsystem::DesignatedWorld = nullptr;
			UE::Toolset::FToolsetRegistration Registration(ProviderClass);

			UAsyncFunctionResultString* Result = UToolsetRegistry::ExecuteTool(
				RegistrationTestWorldPatternSubsystemName, TEXT("BumpAndRead"), TEXT("{}"));

			// The failure has to be reported. Falling back to the class default object would run the
			// tool against state no world owns and report success, which is the outcome worth
			// keeping a test against.
			TestTrue("ReportedUnresolvedTarget",
				Result->Error.Contains(TEXT("dispatch target could not be resolved")));
			TestEqual(TEXT("CdoUntouched"),
				GetDefault<UToolsetRegistrationTestWorldPatternSubsystem>()->BumpCount, 0);
		});

		It(TEXT("is none while only an editor world exists."), [this]()
		{
			// Today's policy, recorded rather than endorsed: the resolver admits only Game and PIE
			// worlds, so a world-scoped toolset has no target for most of an editor session. Reads
			// null when ToolsetRegistryEngine has installed its resolver and also when nothing has,
			// so it stands as a marker for the editor-world follow-up rather than a guard.
			TestNull("NoWorldContextOutsidePlay", UE::Toolset::ResolveWorldContext());
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
