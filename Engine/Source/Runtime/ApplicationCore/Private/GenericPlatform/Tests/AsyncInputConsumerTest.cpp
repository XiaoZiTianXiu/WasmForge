// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GenericPlatform/AsyncInputConsumer.h"
#include "GenericPlatform/GenericPlatformInputEvent.h"

#include "Containers/Array.h"
#include "Misc/AutomationTest.h"
#include "Misc/Optional.h"
#include "UObject/NameTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

// Unit coverage for FAsyncInputConsumer's drain + analog-coalescing logic. Everything here runs
// on the calling thread with hand-built FGenericPlatformInputEvents — no real input device, no
// input thread, no Slate. The coalescing path is the subtle, recently-added piece (it is what stops
// the input thread oversampling absolute analog axes and inflating stick/camera values past 1.0 when
// the game thread runs slower than the input thread), so most cases target it.

namespace UE::AsyncInputConsumerTest::Private
{
	// Records what the base class dispatched, so a test can assert on the drained-and-(maybe)-coalesced
	// stream. bCoalesceAnalogAxisInput is exposed through the constructor so each test picks the mode.
	class FRecordingConsumer final : public FAsyncInputConsumer
	{
	public:
		explicit FRecordingConsumer(bool bInCoalesceAnalog)
		{
			bCoalesceAnalogAxisInput = bInCoalesceAnalog;
		}

		struct FRecordedAnalog
		{
			FName          KeyName;
			FInputDeviceId InputDevice;
			float          AnalogValue = 0.0f;
		};

		// Ordered log of every analog sample dispatched this drain.
		TArray<FRecordedAnalog> Analogs;

		// Ordered log of every key-down KeyCode dispatched (stands in for "non-analog, must stay FIFO").
		TArray<int32> KeyDowns;

		// Single combined order log so a test can assert relative ordering across event kinds.
		// 'A' = analog, 'K' = key down.
		TArray<TCHAR> Order;

		void Reset()
		{
			Analogs.Reset();
			KeyDowns.Reset();
			Order.Reset();
		}

		virtual void OnControllerAnalog(uint64 /*EventTimestamp*/, const FInputEventControllerAnalog& Event) override
		{
			Analogs.Add({ Event.KeyName, Event.InputDevice, Event.AnalogValue });
			Order.Add(TCHAR('A'));
		}

		virtual void OnKeyDown(uint64 /*EventTimestamp*/, const FInputEventKeyDown& Event) override
		{
			KeyDowns.Add(Event.KeyCode);
			Order.Add(TCHAR('K'));
		}
	};

	// Build + enqueue a controller-analog sample. Mirrors how FMultiThreadedInputMessageHandler
	// constructs the payload (Emplace into the variant), but with a fixed timestamp.
	void EnqueueAnalog(FAsyncInputConsumer& Consumer, FName KeyName, FInputDeviceId Device, float Value)
	{
		FGenericPlatformInputEvent Event;
		Event.EventTimestamp = 1;
		Event.Payload.Emplace<FInputEventControllerAnalog>(FInputEventControllerAnalog{ KeyName, FPlatformUserId(), Device, Value });
		Consumer.EnqueueEvent(MoveTemp(Event));
	}

	void EnqueueKeyDown(FAsyncInputConsumer& Consumer, int32 KeyCode)
	{
		FGenericPlatformInputEvent Event;
		Event.EventTimestamp = 1;
		Event.Payload.Emplace<FInputEventKeyDown>(FInputEventKeyDown{ KeyCode, /*CharacterCode*/ 0u, /*bRepeat*/ false });
		Consumer.EnqueueEvent(MoveTemp(Event));
	}

	FInputDeviceId MakeDevice(int32 Id)
	{
		return FInputDeviceId::CreateFromInternalId(Id);
	}
}

using namespace UE::AsyncInputConsumerTest::Private;

// A repeated absolute-axis sample for one (axis, device) must collapse to a single dispatch carrying
// the LATEST value. This is the literal regression guard for the "input thread makes the camera too
// fast / too sensitive" bug: replaying every oversampled position would sum past 1.0 in UPlayerInput.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAsyncInputConsumerCoalesceLatestTest,
	"System.Runtime.ApplicationCore.AsyncInputConsumer.CoalesceLatestSample",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)

bool FAsyncInputConsumerCoalesceLatestTest::RunTest(const FString& /*Parameters*/)
{
	FRecordingConsumer Consumer(/*bInCoalesceAnalog*/ true);
	const FInputDeviceId Device = MakeDevice(1);
	const FName Axis(TEXT("Gamepad_RightX"));

	EnqueueAnalog(Consumer, Axis, Device, 0.20f);
	EnqueueAnalog(Consumer, Axis, Device, 0.50f);
	EnqueueAnalog(Consumer, Axis, Device, 0.80f);
	EnqueueAnalog(Consumer, Axis, Device, 1.00f);

	Consumer.ProcessQueuedEvents();

	TestEqual(TEXT("Four samples for one axis collapse to a single dispatch"), Consumer.Analogs.Num(), 1);
	if (Consumer.Analogs.Num() == 1)
	{
		TestEqual(TEXT("The surviving sample is the latest value"), Consumer.Analogs[0].AnalogValue, 1.00f);
	}
	return true;
}

// Paired stick axes (RightX / RightY) are distinct FNames, so they must NOT collapse into each other:
// each keeps its own latest sample. Guards the (KeyName, InputDevice) tuple key — a name-blind key
// would desync a 2D stick.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAsyncInputConsumerCoalescePairedAxesTest,
	"System.Runtime.ApplicationCore.AsyncInputConsumer.CoalescePairedAxesIndependent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)

bool FAsyncInputConsumerCoalescePairedAxesTest::RunTest(const FString& /*Parameters*/)
{
	FRecordingConsumer Consumer(/*bInCoalesceAnalog*/ true);
	const FInputDeviceId Device = MakeDevice(1);
	const FName AxisX(TEXT("Gamepad_RightX"));
	const FName AxisY(TEXT("Gamepad_RightY"));

	EnqueueAnalog(Consumer, AxisX, Device, 0.10f);
	EnqueueAnalog(Consumer, AxisY, Device, 0.20f);
	EnqueueAnalog(Consumer, AxisX, Device, 0.30f);
	EnqueueAnalog(Consumer, AxisY, Device, 0.40f);

	Consumer.ProcessQueuedEvents();

	TestEqual(TEXT("Two distinct axes yield two dispatches"), Consumer.Analogs.Num(), 2);

	float LatestX = -1.0f;
	float LatestY = -1.0f;
	for (const FRecordingConsumer::FRecordedAnalog& Sample : Consumer.Analogs)
	{
		if (Sample.KeyName == AxisX) { LatestX = Sample.AnalogValue; }
		else if (Sample.KeyName == AxisY) { LatestY = Sample.AnalogValue; }
	}
	TestEqual(TEXT("RightX keeps its own latest value"), LatestX, 0.30f);
	TestEqual(TEXT("RightY keeps its own latest value"), LatestY, 0.40f);
	return true;
}

// The same axis name reported by two different devices must stay separate — split-screen / multiple
// controllers must not coalesce across each other.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAsyncInputConsumerCoalescePerDeviceTest,
	"System.Runtime.ApplicationCore.AsyncInputConsumer.CoalescePerDeviceIndependent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)

bool FAsyncInputConsumerCoalescePerDeviceTest::RunTest(const FString& /*Parameters*/)
{
	FRecordingConsumer Consumer(/*bInCoalesceAnalog*/ true);
	const FInputDeviceId Device0 = MakeDevice(1);
	const FInputDeviceId Device1 = MakeDevice(2);
	const FName Axis(TEXT("Gamepad_LeftX"));

	EnqueueAnalog(Consumer, Axis, Device0, 0.25f);
	EnqueueAnalog(Consumer, Axis, Device1, 0.55f);
	EnqueueAnalog(Consumer, Axis, Device0, 0.35f);
	EnqueueAnalog(Consumer, Axis, Device1, 0.65f);

	Consumer.ProcessQueuedEvents();

	TestEqual(TEXT("Same axis on two devices yields two dispatches"), Consumer.Analogs.Num(), 2);

	float Latest0 = -1.0f;
	float Latest1 = -1.0f;
	for (const FRecordingConsumer::FRecordedAnalog& Sample : Consumer.Analogs)
	{
		if (Sample.InputDevice == Device0) { Latest0 = Sample.AnalogValue; }
		else if (Sample.InputDevice == Device1) { Latest1 = Sample.AnalogValue; }
	}
	TestEqual(TEXT("Device 0 keeps its own latest value"), Latest0, 0.35f);
	TestEqual(TEXT("Device 1 keeps its own latest value"), Latest1, 0.65f);
	return true;
}

// Coalescing must only affect analog samples: non-analog events still dispatch, in FIFO order, and the
// single surviving (latest) analog stays in its original position relative to them.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAsyncInputConsumerCoalescePreservesOrderTest,
	"System.Runtime.ApplicationCore.AsyncInputConsumer.CoalescePreservesNonAnalogOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)

bool FAsyncInputConsumerCoalescePreservesOrderTest::RunTest(const FString& /*Parameters*/)
{
	FRecordingConsumer Consumer(/*bInCoalesceAnalog*/ true);
	const FInputDeviceId Device = MakeDevice(1);
	const FName Axis(TEXT("Gamepad_RightX"));

	// Interleave: key(10), analog(0.2), key(20), analog(0.9). The two analog samples collapse to the
	// latest (0.9) at the position of the LAST analog; both keys survive in order.
	EnqueueKeyDown(Consumer, 10);
	EnqueueAnalog(Consumer, Axis, Device, 0.20f);
	EnqueueKeyDown(Consumer, 20);
	EnqueueAnalog(Consumer, Axis, Device, 0.90f);

	Consumer.ProcessQueuedEvents();

	TestEqual(TEXT("Both key-downs dispatch"), Consumer.KeyDowns.Num(), 2);
	if (Consumer.KeyDowns.Num() == 2)
	{
		TestEqual(TEXT("Key order preserved (first)"), Consumer.KeyDowns[0], 10);
		TestEqual(TEXT("Key order preserved (second)"), Consumer.KeyDowns[1], 20);
	}
	TestEqual(TEXT("Analog collapses to one dispatch"), Consumer.Analogs.Num(), 1);
	if (Consumer.Analogs.Num() == 1)
	{
		TestEqual(TEXT("Surviving analog is the latest value"), Consumer.Analogs[0].AnalogValue, 0.90f);
	}

	// Expected combined order: K(10), K(20), A(0.9) — the analog rides at the LAST analog's slot.
	if (TestEqual(TEXT("Three events dispatched total"), Consumer.Order.Num(), 3) && Consumer.Order.Num() == 3)
	{
		TestEqual(TEXT("Order[0] is a key"),   Consumer.Order[0], TCHAR('K'));
		TestEqual(TEXT("Order[1] is a key"),   Consumer.Order[1], TCHAR('K'));
		TestEqual(TEXT("Order[2] is analog"),  Consumer.Order[2], TCHAR('A'));
	}
	return true;
}

// With coalescing OFF (the base-class default), every analog sample is delivered losslessly and in
// order. Proves the flag actually gates the behavior and that the default path drops nothing.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAsyncInputConsumerNoCoalesceTest,
	"System.Runtime.ApplicationCore.AsyncInputConsumer.NoCoalesceDeliversEverySample",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)

bool FAsyncInputConsumerNoCoalesceTest::RunTest(const FString& /*Parameters*/)
{
	FRecordingConsumer Consumer(/*bInCoalesceAnalog*/ false);
	const FInputDeviceId Device = MakeDevice(1);
	const FName Axis(TEXT("Gamepad_RightX"));

	EnqueueAnalog(Consumer, Axis, Device, 0.20f);
	EnqueueAnalog(Consumer, Axis, Device, 0.50f);
	EnqueueAnalog(Consumer, Axis, Device, 0.80f);

	Consumer.ProcessQueuedEvents();

	TestEqual(TEXT("Every sample is delivered when coalescing is off"), Consumer.Analogs.Num(), 3);
	if (Consumer.Analogs.Num() == 3)
	{
		TestEqual(TEXT("Sample 0 in order"), Consumer.Analogs[0].AnalogValue, 0.20f);
		TestEqual(TEXT("Sample 1 in order"), Consumer.Analogs[1].AnalogValue, 0.50f);
		TestEqual(TEXT("Sample 2 in order"), Consumer.Analogs[2].AnalogValue, 0.80f);
	}
	return true;
}

// Draining an empty queue is a no-op (no crash, nothing dispatched), and a second drain after more
// input picks up only the new events — i.e. the queue is actually consumed each call.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAsyncInputConsumerDrainSemanticsTest,
	"System.Runtime.ApplicationCore.AsyncInputConsumer.DrainSemantics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)

bool FAsyncInputConsumerDrainSemanticsTest::RunTest(const FString& /*Parameters*/)
{
	FRecordingConsumer Consumer(/*bInCoalesceAnalog*/ true);
	const FInputDeviceId Device = MakeDevice(1);
	const FName Axis(TEXT("Gamepad_RightX"));

	// Empty drain.
	Consumer.ProcessQueuedEvents();
	TestEqual(TEXT("Empty drain dispatches nothing"), Consumer.Analogs.Num(), 0);

	// First batch.
	EnqueueAnalog(Consumer, Axis, Device, 0.40f);
	Consumer.ProcessQueuedEvents();
	TestEqual(TEXT("First drain delivers the one sample"), Consumer.Analogs.Num(), 1);

	// Second batch — must not re-deliver the first.
	Consumer.Reset();
	EnqueueAnalog(Consumer, Axis, Device, 0.70f);
	Consumer.ProcessQueuedEvents();
	TestEqual(TEXT("Second drain delivers only the new sample"), Consumer.Analogs.Num(), 1);
	if (Consumer.Analogs.Num() == 1)
	{
		TestEqual(TEXT("Second drain value is the new one"), Consumer.Analogs[0].AnalogValue, 0.70f);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
