// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EngineLogs.h"
#include "GameFramework/Actor.h"
#include "Misc/CString.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Module/RigVMTrait_ModuleEventDependency_ActorComponentClassPrimaryTickFunction.h"
#include "UObject/StrongObjectPtr.h"

#include <atomic>
#include <catch2/catch_test_macros.hpp>

// Regression coverage for UE-395105.
//
// An Actor Component by Class dependency on UMoverComponent did nothing: Mover never ticks its primary tick function, and
// FTickFunction::AddPrerequisite drops a link to a tick function that cannot tick. The UAF event then ran in any order against movement, so a rig read
// last frame's mesh transform. The dependency must warn when its target component can never tick.

namespace UE::UAF::Tests::ModuleEventDependency
{
	// Counts the dependency's "never ticks" warnings while in scope
	class FScopedNeverTicksWarningCounter : public FOutputDevice
	{
	public:
		FScopedNeverTicksWarningCounter()
		{
			// Warnings of earlier tests may still be buffered, they must not reach this counter
			GLog->Flush();
			GLog->AddOutputDevice(this);
		}

		virtual ~FScopedNeverTicksWarningCounter() override
		{
			GLog->RemoveOutputDevice(this);
		}

		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (Category == LogAnimation.GetCategoryName() && Verbosity == ELogVerbosity::Warning && FCString::Strstr(Message, TEXT("never ticks")) != nullptr)
			{
				++NumWarnings;
			}
		}

		virtual bool CanBeUsedOnAnyThread() const override
		{
			return true;
		}

		int32 GetNumWarnings() const
		{
			GLog->Flush();
			return NumWarnings;
		}

	private:
		std::atomic<int32> NumWarnings = 0;
	};

	// An actor that owns a stand-in for the UAF component plus one target component of the requested class
	struct FDependencyFixture
	{
		TStrongObjectPtr<AActor> Actor;
		USceneComponent* HostComponent = nullptr;
		UActorComponent* TargetComponent = nullptr;

		// Stands in for the module event tick function, which can tick. AddPrerequisite drops the link when either side cannot.
		FActorComponentTickFunction ModuleTickFunction;

		explicit FDependencyFixture(TSubclassOf<UActorComponent> TargetClass)
		{
			Actor.Reset(NewObject<AActor>(GetTransientPackage(), NAME_None, RF_Transient));

			HostComponent = NewObject<USceneComponent>(Actor.Get(), TEXT("Host"));
			Actor->AddOwnedComponent(HostComponent);

			TargetComponent = NewObject<UActorComponent>(Actor.Get(), TargetClass.Get(), TEXT("Target"));
			Actor->AddOwnedComponent(TargetComponent);

			ModuleTickFunction.bCanEverTick = true;
		}

		void AddDependency(TSubclassOf<UActorComponent> TargetClass, EAnimNextModuleEventDependencyOrdering Ordering)
		{
			FRigVMTrait_ModuleEventDependency_ActorComponentClassPrimaryTickFunction Dependency;
			Dependency.ComponentClass = TargetClass;
			Dependency.Ordering = Ordering;

			Dependency.OnAddDependency(FModuleDependencyContext(HostComponent, ModuleTickFunction));
		}
	};
}

TEST_CASE("ModuleEventDependency.ActorComponentClass.WarnsWhenTheTargetNeverTicks", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF::Tests::ModuleEventDependency;

	// Primitive components do not tick by default, as UMoverComponent does not
	REQUIRE_FALSE(GetDefault<UStaticMeshComponent>()->PrimaryComponentTick.bCanEverTick);

	SECTION("Before")
	{
		FDependencyFixture Fixture(UStaticMeshComponent::StaticClass());
		FScopedNeverTicksWarningCounter WarningCounter;
		Fixture.AddDependency(UStaticMeshComponent::StaticClass(), EAnimNextModuleEventDependencyOrdering::Before);
		CHECK_EQUAL(WarningCounter.GetNumWarnings(), 1);
	}

	SECTION("After")
	{
		FDependencyFixture Fixture(UStaticMeshComponent::StaticClass());
		FScopedNeverTicksWarningCounter WarningCounter;
		Fixture.AddDependency(UStaticMeshComponent::StaticClass(), EAnimNextModuleEventDependencyOrdering::After);
		CHECK_EQUAL(WarningCounter.GetNumWarnings(), 1);
	}
}

TEST_CASE("ModuleEventDependency.ActorComponentClass.OrdersAfterATickingTarget", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF::Tests::ModuleEventDependency;

	REQUIRE(GetDefault<USkeletalMeshComponent>()->PrimaryComponentTick.bCanEverTick);

	FDependencyFixture Fixture(USkeletalMeshComponent::StaticClass());
	FScopedNeverTicksWarningCounter WarningCounter;
	Fixture.AddDependency(USkeletalMeshComponent::StaticClass(), EAnimNextModuleEventDependencyOrdering::Before);

	CHECK_EQUAL(WarningCounter.GetNumWarnings(), 0);

	const TArray<FTickPrerequisite>& Prerequisites = Fixture.ModuleTickFunction.GetPrerequisites();
	REQUIRE(Prerequisites.Num() == 1);
	CHECK(Prerequisites[0].PrerequisiteTickFunction == &Fixture.TargetComponent->PrimaryComponentTick);
}
