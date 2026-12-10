// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EventManager.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

// UE 5.9: a module outside Chaos that registers its own event type instantiates TEventContainer::DispatchConsumerData,
// which reads Chaos::Private::bEventManagerDispatchEmptyEvents. Without CHAOS_API on that global this file does not link in a
// modular build (unresolved external), so the editor link is the regression test and the run checks the round trip.
namespace UE::Physics::Tests::EventManager
{
	struct FTestPayload
	{
		int32 Value = 0;
		void Reset() { Value = 0; }
	};

	struct FTestHandler
	{
		int32 Calls = 0;
		int32 LastValue = 0;
		void Handle(const FTestPayload& Payload)
		{
			++Calls;
			LastValue = Payload.Value;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhysicsEventManagerCustomEventTest, "System.Engine.Physics.EventManager.CustomEvent", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FPhysicsEventManagerCustomEventTest::RunTest(const FString& Parameters)
{
	using namespace UE::Physics::Tests::EventManager;

	FTestHandler Handler;
	{
		Chaos::FEventManager Manager(Chaos::EMultiBufferMode::Double);
		Manager.RegisterEvent<FTestPayload>(Chaos::EEventType::Collision, [](const Chaos::FPBDRigidsSolver*, FTestPayload& Payload, bool)
		{
			Payload.Value = 7;
		});
		Manager.RegisterHandler<FTestPayload, FTestHandler>(Chaos::EEventType::Collision, &Handler, &FTestHandler::Handle);

		// What the solver does each step (fill, flip), then the game thread's dispatch
		Manager.FillProducerData(nullptr);
		Manager.FlipBuffersIfRequired();
		Manager.DispatchEvents();

		Manager.UnregisterHandler(Chaos::EEventType::Collision, &Handler);
		Manager.UnregisterEvent(Chaos::EEventType::Collision);
	}

	TestEqual(TEXT("handler calls"), Handler.Calls, 1);
	TestEqual(TEXT("dispatched value"), Handler.LastValue, 7);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
