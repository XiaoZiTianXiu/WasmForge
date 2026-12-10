// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Math/NumericLimits.h"

#if WITH_AUTOMATION_TESTS

#include "UnrealCanvasViewportStreamer.h"

namespace UE::UnrealCanvasBridge::Tests::ViewportStreamRequests
{
	using namespace UE::UnrealCanvasBridge::ViewportStream;

	TArray<uint8> Message(uint8 Op, float A, float B, float C)
	{
		TArray<uint8> Bytes;
		Bytes.Add(NavigationTag);
		Bytes.Add(Op);
		for (const float Value : {A, B, C})
		{
			Bytes.Append(reinterpret_cast<const uint8*>(&Value), sizeof(Value));
		}
		return Bytes;
	}

	float FromBytes(uint8 B0, uint8 B1, uint8 B2, uint8 B3)
	{
		const uint8 Bytes[4] = {B0, B1, B2, B3};
		float Value;
		FMemory::Memcpy(&Value, Bytes, sizeof(Value));
		return Value;
	}

	/** A float whose little-endian bytes include 0x01, the request byte. */
	float WithRequestByte()
	{
		return FromBytes(0x01, 0x01, 0x80, 0x3F);
	}

	float Infinity()
	{
		return FromBytes(0x00, 0x00, 0x80, 0x7F);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasViewportStreamRequestsHellos,
	"UnrealCanvas.ViewportStream.Requests.Hellos",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasViewportStreamRequestsHellos::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::ViewportStreamRequests;

	FClientRequests Requests;
	TArray<FNavigationInput> Inputs;
	const uint8 Hello[] = {CameraHello, NavigationHello, RequestByte};
	Requests.Receive(Hello, Inputs);
	TestTrue(TEXT("the camera hello is read"), Requests.WantsCamera());
	TestTrue(TEXT("the navigation hello is read"), Requests.SendsNavigation());
	TestTrue(TEXT("the request after the hellos waits"), Requests.HasPendingRequest());
	TestEqual(TEXT("no navigation input"), Inputs.Num(), 0);

	FClientRequests Older;
	const uint8 CameraOnly[] = {CameraHello, 0x7E, RequestByte};
	Older.Receive(CameraOnly, Inputs);
	TestTrue(TEXT("a reader without the navigation hello still gets the camera"), Older.WantsCamera());
	TestFalse(TEXT("and is not sent the navigation flag"), Older.SendsNavigation());
	TestTrue(TEXT("an unknown byte is skipped"), Older.HasPendingRequest());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasViewportStreamRequestsHeldRequest,
	"UnrealCanvas.ViewportStream.Requests.HeldRequest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasViewportStreamRequestsHeldRequest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::ViewportStreamRequests;

	FClientRequests Requests;
	TArray<FNavigationInput> Inputs;
	const uint8 Hello[] = {NavigationHello};
	Requests.Receive(Hello, Inputs);

	TArray<uint8> Bytes = {RequestByte, RequestByte};
	Bytes.Append(Message(static_cast<uint8>(ENavigationOp::Look), 1.0f, 2.0f, 0.0f));
	Requests.Receive(Bytes, Inputs);
	TestTrue(TEXT("the first request waits"), Requests.HasPendingRequest());
	TestEqual(TEXT("input behind a second request waits with it"), Inputs.Num(), 0);
	TestEqual(TEXT("the held bytes count against the room"), Requests.GetFreeBytes(), FClientRequests::MaxHeldBytes - 1 - NavigationMessageBytes);

	Requests.ClearPendingRequest();
	Requests.Receive({}, Inputs);
	TestTrue(TEXT("the held request waits once the first is answered"), Requests.HasPendingRequest());
	TestEqual(TEXT("and the input behind it is read"), Inputs.Num(), 1);
	TestEqual(TEXT("nothing is held"), Requests.GetFreeBytes(), FClientRequests::MaxHeldBytes);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasViewportStreamRequestsNavigation,
	"UnrealCanvas.ViewportStream.Requests.Navigation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasViewportStreamRequestsNavigation::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::ViewportStreamRequests;

	FClientRequests Requests;
	TArray<FNavigationInput> Inputs;
	const uint8 Hello[] = {NavigationHello, RequestByte};
	Requests.Receive(Hello, Inputs);

	const float Tricky = WithRequestByte();
	const TArray<uint8> Orbit = Message(static_cast<uint8>(ENavigationOp::Orbit), Tricky, -3.5f, 250.0f);
	Requests.Receive(MakeArrayView(Orbit.GetData(), 5), Inputs);
	TestEqual(TEXT("a partial message is held"), Inputs.Num(), 0);
	Requests.Receive(MakeArrayView(Orbit.GetData() + 5, Orbit.Num() - 5), Inputs);
	if (TestEqual(TEXT("the message is read once whole"), Inputs.Num(), 1))
	{
		TestTrue(TEXT("op"), Inputs[0].Op == ENavigationOp::Orbit);
		TestEqual(TEXT("A"), Inputs[0].A, Tricky);
		TestEqual(TEXT("B"), Inputs[0].B, -3.5f);
		TestEqual(TEXT("C"), Inputs[0].C, 250.0f);
	}
	Requests.ClearPendingRequest();
	Requests.Receive({}, Inputs);
	TestFalse(TEXT("payload bytes equal to the request byte are not requests"), Requests.HasPendingRequest());

	Inputs.Reset();
	TArray<uint8> Bytes = Message(0x7F, 1.0f, 1.0f, 1.0f);
	Bytes.Append(Message(static_cast<uint8>(ENavigationOp::Move), 0.0f, Infinity(), 0.0f));
	Bytes.Append(Message(static_cast<uint8>(ENavigationOp::End), 0.0f, 0.0f, 0.0f));
	Requests.Receive(Bytes, Inputs);
	if (TestEqual(TEXT("an unknown op and a value that is not finite are skipped whole"), Inputs.Num(), 1))
	{
		TestTrue(TEXT("the message after them is read"), Inputs[0].Op == ENavigationOp::End);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasViewportStreamRequestsBounds,
	"UnrealCanvas.ViewportStream.Requests.Bounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasViewportStreamRequestsBounds::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::ViewportStreamRequests;

	FClientRequests Requests;
	TArray<FNavigationInput> Inputs;
	const uint8 Hello[] = {NavigationHello};
	Requests.Receive(Hello, Inputs);

	TArray<uint8> Bytes = Message(static_cast<uint8>(ENavigationOp::Fly), TNumericLimits<float>::Max(), 0.0f, 0.0f);
	Bytes.Append(Message(static_cast<uint8>(ENavigationOp::Orbit), 0.0f, 0.0f, -2.0f * MaxNavigationValue));
	Bytes.Append(Message(static_cast<uint8>(ENavigationOp::Move), MaxNavigationValue, -MaxNavigationValue, 0.0f));
	Bytes.Append(Message(static_cast<uint8>(ENavigationOp::Pan), 4.0f, -2.0f, 0.0f));
	Bytes.Append(Message(static_cast<uint8>(static_cast<uint8>(ENavigationOp::Pan) + 1), 1.0f, 1.0f, 1.0f));
	Requests.Receive(Bytes, Inputs);
	if (TestEqual(TEXT("values past the limit, however finite, are skipped whole"), Inputs.Num(), 2))
	{
		TestTrue(TEXT("a value at the limit is read"), Inputs[0].Op == ENavigationOp::Move);
		TestEqual(TEXT("A at the limit"), Inputs[0].A, MaxNavigationValue);
		TestTrue(TEXT("a pan is read"), Inputs[1].Op == ENavigationOp::Pan);
		TestEqual(TEXT("its A"), Inputs[1].A, 4.0f);
		TestEqual(TEXT("its B"), Inputs[1].B, -2.0f);
	}
	TestEqual(TEXT("nothing is held"), Requests.GetFreeBytes(), FClientRequests::MaxHeldBytes);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasViewportStreamRequestsNoHello,
	"UnrealCanvas.ViewportStream.Requests.NoHello",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasViewportStreamRequestsNoHello::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::ViewportStreamRequests;

	FClientRequests Requests;
	TArray<FNavigationInput> Inputs;
	Requests.Receive(Message(static_cast<uint8>(ENavigationOp::Look), WithRequestByte(), 0.0f, 0.0f), Inputs);
	TestEqual(TEXT("a client that did not say the hello sends no navigation"), Inputs.Num(), 0);
	TestTrue(TEXT("its bytes are read one at a time, as a streamer without navigation reads them"), Requests.HasPendingRequest());
	return true;
}

#endif // WITH_AUTOMATION_TESTS
