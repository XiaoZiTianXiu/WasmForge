// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/ToolsetCoreTestFixtures.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Features/IModularFeatures.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Templates/UniquePtr.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#include "ToolsetCore/ToolsetRegistrar.h"
#include "ToolsetCore/ToolsetRegistration.h"

namespace UE::Toolset::Test
{
	// Records what the helper asked for, and can refuse, which a real registry only does for
	// reasons this module knows nothing about.
	class FFakeRegistrar : public IToolsetRegistrar
	{
	public:
		virtual bool RegisterToolsetClass(UClass* ProviderClass) override
		{
			if (IsTestProvider(ProviderClass))
			{
				Registered.Add(ProviderClass);
			}
			return bAccept;
		}

		virtual void UnregisterToolsetClass(UClass* ProviderClass) override
		{
			if (IsTestProvider(ProviderClass))
			{
				Unregistered.Add(ProviderClass);
			}
		}

		bool bAccept = true;
		TArray<UClass*> Registered;
		TArray<UClass*> Unregistered;

	private:
		static bool IsTestProvider(const UClass* ProviderClass)
		{
			return ProviderClass && ProviderClass->IsChildOf(UToolsetCoreTestProvider::StaticClass());
		}
	};

	// GetModularFeature hands back the first implementation, so a fake only gets used once any
	// real registrar is out of the way. Restores on scope exit whether or not one was present.
	class FScopedOnlyRegistrar
	{
	public:
		explicit FScopedOnlyRegistrar(IToolsetRegistrar& InFake)
			: Fake(InFake)
		{
			IModularFeatures& Features = IModularFeatures::Get();
			Displaced = Features.GetModularFeatureImplementation(
				IToolsetRegistrar::ModularFeatureName, 0);
			if (Displaced)
			{
				Features.UnregisterModularFeature(IToolsetRegistrar::ModularFeatureName, Displaced);
			}
			Features.RegisterModularFeature(IToolsetRegistrar::ModularFeatureName, &Fake);
		}

		~FScopedOnlyRegistrar()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			Features.UnregisterModularFeature(IToolsetRegistrar::ModularFeatureName, &Fake);
			if (Displaced)
			{
				Features.RegisterModularFeature(IToolsetRegistrar::ModularFeatureName, Displaced);
			}
		}

	private:
		IToolsetRegistrar& Fake;
		IModularFeature* Displaced = nullptr;
	};

	// Built at runtime so a test can rename it aside the way a reload does, which a native
	// class would not survive.
	UClass* MakeTransientProviderClass(FName Name)
	{
		UClass* Class = NewObject<UClass>(GetTransientPackage(), Name, RF_Transient);
		Class->SetSuperStruct(UToolsetCoreTestProvider::StaticClass());
		return Class;
	}
}

BEGIN_DEFINE_SPEC(FToolsetRegistrationSpec, "AIAssistant.ToolsetCore.ToolsetRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
		| EAutomationTestFlags::CriticalPriority)
END_DEFINE_SPEC(FToolsetRegistrationSpec)

void FToolsetRegistrationSpec::Define()
{
	using namespace UE::Toolset;

	Describe(TEXT("FToolsetRegistration"), [this]()
	{
		It(TEXT("registers with a registrar that is already present."), [this]()
		{
			Test::FFakeRegistrar Fake;
			Test::FScopedOnlyRegistrar OnlyFake(Fake);

			FToolsetRegistration Registration(UToolsetCoreTestProvider::StaticClass());

			TestTrue("Registered", Registration.IsRegistered());
			TestEqual(TEXT("AskedOnce"), Fake.Registered.Num(), 1);
		});

		It(TEXT("registers when a registrar appears after construction."), [this]()
		{
			Test::FFakeRegistrar Fake;
			IModularFeatures& Features = IModularFeatures::Get();
			IModularFeature* Displaced = Features.GetModularFeatureImplementation(
				IToolsetRegistrar::ModularFeatureName, 0);
			if (Displaced)
			{
				Features.UnregisterModularFeature(IToolsetRegistrar::ModularFeatureName, Displaced);
			}
			ON_SCOPE_EXIT
			{
				if (Displaced)
				{
					Features.RegisterModularFeature(
						IToolsetRegistrar::ModularFeatureName, Displaced);
				}
			};

			// Constructed with nothing to register against, which is the case the helper exists
			// for: an owner should not have to know when a registry shows up.
			FToolsetRegistration Registration(UToolsetCoreTestProvider::StaticClass());
			TestFalse("NotYetRegistered", Registration.IsRegistered());

			Features.RegisterModularFeature(IToolsetRegistrar::ModularFeatureName, &Fake);
			ON_SCOPE_EXIT
			{
				Features.UnregisterModularFeature(IToolsetRegistrar::ModularFeatureName, &Fake);
			};

			TestTrue("RegisteredOnArrival", Registration.IsRegistered());
			TestEqual(TEXT("AskedOnce"), Fake.Registered.Num(), 1);
		});

		It(TEXT("reports not registered when the registrar refuses."), [this]()
		{
			Test::FFakeRegistrar Fake;
			Fake.bAccept = false;
			Test::FScopedOnlyRegistrar OnlyFake(Fake);

			FToolsetRegistration Registration(UToolsetCoreTestProvider::StaticClass());

			// Asked and refused, rather than never asked - latching on a refusal would strand
			// the provider even once a registrar that would accept it arrives.
			TestEqual(TEXT("Asked"), Fake.Registered.Num(), 1);
			TestFalse("NotRegistered", Registration.IsRegistered());
		});

		It(TEXT("unregisters on destruction."), [this]()
		{
			Test::FFakeRegistrar Fake;
			Test::FScopedOnlyRegistrar OnlyFake(Fake);

			{
				FToolsetRegistration Registration(UToolsetCoreTestProvider::StaticClass());
				TestEqual(TEXT("NothingUnregisteredYet"), Fake.Unregistered.Num(), 0);
			}

			TestEqual(TEXT("UnregisteredOnce"), Fake.Unregistered.Num(), 1);
		});

		It(TEXT("unregisters the replacement once live coding supersedes the class."), [this]()
		{
			Test::FFakeRegistrar Fake;
			Test::FScopedOnlyRegistrar OnlyFake(Fake);

			const FName ClassName = MakeUniqueObjectName(
				GetTransientPackage(), UClass::StaticClass(), TEXT("ToolsetRegistrationReloadTest"));
			TStrongObjectPtr<UClass> Superseded(Test::MakeTransientProviderClass(ClassName));
			TUniquePtr<FToolsetRegistration> Registration =
				MakeUnique<FToolsetRegistration>(Superseded.Get());
			TestTrue("Registered", Registration->IsRegistered());

			// What a reload does to the old class before the owner next looks at it.
			const FName SupersededName = MakeUniqueObjectName(
				GetTransientPackage(), UClass::StaticClass(), TEXT("LIVECODING_ToolsetRegistrationReloadTest"));
			Superseded->Rename(*SupersededName.ToString(), GetTransientPackage(),
				REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
			Superseded->ClassFlags |= CLASS_NewerVersionExists;
			TStrongObjectPtr<UClass> Replacement(Test::MakeTransientProviderClass(ClassName));

			Registration.Reset();

			// The superseded class no longer carries the name it was registered under, so
			// unregistering it would find nothing and strand the replacement's registration.
			if (TestEqual(TEXT("UnregisteredOnce"), Fake.Unregistered.Num(), 1))
			{
				TestTrue("UnregisteredReplacement", Fake.Unregistered[0] == Replacement.Get());
			}
		});

		It(TEXT("drops its claim when the registrar goes away."), [this]()
		{
			Test::FFakeRegistrar Fake;
			Test::FScopedOnlyRegistrar OnlyFake(Fake);

			FToolsetRegistration Registration(UToolsetCoreTestProvider::StaticClass());
			TestTrue("Registered", Registration.IsRegistered());

			IModularFeatures::Get().UnregisterModularFeature(
				IToolsetRegistrar::ModularFeatureName, &Fake);
			TestFalse("ClaimDropped", Registration.IsRegistered());

			// Put it back so the scope guard's own unregister is balanced.
			IModularFeatures::Get().RegisterModularFeature(
				IToolsetRegistrar::ModularFeatureName, &Fake);
		});
	});

	Describe(TEXT("IToolsetProvider defaults"), [this]()
	{
		It(TEXT("are static dispatch on the class default object."), [this]()
		{
			const IToolsetProvider* Provider =
				GetDefault<UToolsetCoreTestProvider>();
			if (!TestNotNull("Provider", Provider))
			{
				return;
			}

			TestFalse("NoInstanceDispatch", Provider->UsesInstanceDispatch());
			TestNull("NoDispatchTarget", Provider->ResolveToolDispatchTarget());
			TestEqual(TEXT("Version"), Provider->GetToolsetVersion(), FString(TEXT("1.0")));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
