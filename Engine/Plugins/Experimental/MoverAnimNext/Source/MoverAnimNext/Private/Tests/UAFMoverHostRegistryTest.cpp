// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "UAFMoverHostRegistryTestTypes.h"
#include "UAFMoverSimulationHost.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::UAF::Mover::Tests
{
	// A host that only records which factory made it
	class FTaggedHost : public IUAFMoverSimulationHost
	{
	public:
		explicit FTaggedHost(int32 InTag)
			: Tag(InTag)
		{
		}

		virtual FMoverDataCollection& GetStepState() override { return StepState; }
		virtual const FMoverDataCollection& GetPreviousStepState() const override { return StepState; }
		virtual FTransform GetVisualRelativeTransform() const override { return FTransform::Identity; }
		virtual bool PredictTrajectory(const FMoverTimeStep&, const FMoverTickStartData&, int32, float, FUAFMoverPredictedTrajectory&) override { return false; }
		virtual const UBaseMovementMode* FindMovementModeByName(FName) const override { return nullptr; }
		virtual bool IsAuthority() const override { return true; }

		const int32 Tag;

	private:
		FMoverDataCollection StepState;
	};

	static FHostFactory MakeFactory(int32 Tag)
	{
		return [Tag](UMoverSimulation&) -> TSharedPtr<IUAFMoverSimulationHost> { return MakeShared<FTaggedHost>(Tag); };
	}

	static int32 TagOf(const TSharedPtr<IUAFMoverSimulationHost>& Host)
	{
		return Host ? static_cast<const FTaggedHost&>(*Host).Tag : INDEX_NONE;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUAFMoverHostRegistryTest,
	"UAF.Mover.HostRegistry.CacheLookupAndMostDerived",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FUAFMoverHostRegistryTest::RunTest(const FString& Parameters)
{
	using namespace UE::UAF::Mover;
	using namespace UE::UAF::Mover::Tests;

	UMoverSimulation* BaseSimulation = NewObject<UUAFMoverHostTestSimulationBase>(GetTransientPackage());
	UMoverSimulation* DerivedSimulation = NewObject<UUAFMoverHostTestSimulationDerived>(GetTransientPackage());
	TStrongObjectPtr<UMoverSimulation> KeepBase(BaseSimulation);
	TStrongObjectPtr<UMoverSimulation> KeepDerived(DerivedSimulation);

	TestNull(TEXT("No host before any factory is registered"), FindOrCreateHost(*BaseSimulation).Get());

	RegisterHostFactory(UUAFMoverHostTestSimulationBase::StaticClass(), MakeFactory(1));

	const TSharedPtr<IUAFMoverSimulationHost> First = FindOrCreateHost(*BaseSimulation);
	const TSharedPtr<IUAFMoverSimulationHost> Second = FindOrCreateHost(*BaseSimulation);
	TestNotNull(TEXT("Registered class gets a host"), First.Get());
	TestTrue(TEXT("The same host is returned twice"), First == Second);
	TestEqual(TEXT("The base factory made the host"), TagOf(First), 1);
	TestEqual(TEXT("A derived simulation uses the base factory when only the base is registered"), TagOf(FindOrCreateHost(*DerivedSimulation)), 1);

	RegisterHostFactory(UUAFMoverHostTestSimulationDerived::StaticClass(), MakeFactory(2));
	TestEqual(TEXT("The most derived factory wins"), TagOf(FindOrCreateHost(*DerivedSimulation)), 2);
	TestEqual(TEXT("The base simulation still uses the base factory"), TagOf(FindOrCreateHost(*BaseSimulation)), 1);

	UnregisterHostFactory(UUAFMoverHostTestSimulationDerived::StaticClass());
	UnregisterHostFactory(UUAFMoverHostTestSimulationBase::StaticClass());
	TestNull(TEXT("No host after the factories are unregistered"), FindOrCreateHost(*DerivedSimulation).Get());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
