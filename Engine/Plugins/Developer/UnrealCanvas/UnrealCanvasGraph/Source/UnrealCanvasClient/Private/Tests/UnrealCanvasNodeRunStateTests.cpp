// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasNodeRunState.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "UnrealCanvasRunStateStore.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * Node run state: is it working, how far along, and what went wrong.
 *
 * Every assertion here is about a state the reference corpus cannot produce. All 2897 nodes across
 * its 332 canvases are `idle` -- so opening any canvas ever authored will never draw a spinner, a
 * percentage or a failure, and none of this code would be covered by so much as one document. What
 * the corpus DOES prove is the trap: three of those idle nodes still carry a `progress` (0.89, 0.8,
 * 0) and two a `statusMessage`, left behind by runs that ended without clearing them. That is why
 * the gates below are asserted as gates rather than as formatting -- a renderer that keyed on the
 * presence of `progress` would paint "89%" on an idle node forever, and no canvas would reveal it.
 */
namespace UnrealCanvasRunStateTest
{
	FUnrealCanvasNodeRunState FromJson(FAutomationTestBase& Test, const TCHAR* Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(FString(Json));
		if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
		{
			Test.AddError(FString::Printf(TEXT("test fixture is not valid JSON: %s"), Json));
			return FUnrealCanvasNodeRunState();
		}
		return FUnrealCanvasNodeRunState::FromNodeJson(Object);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasNodeRunStateParseTest, "UnrealCanvas.NodeRunState.Parse", UnrealCanvasTest::Flags)

bool FUnrealCanvasNodeRunStateParseTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasRunStateTest;

	// The shape 2897 of 2897 corpus nodes have: no run fields at all.
	{
		const FUnrealCanvasNodeRunState State = FromJson(*this, TEXT(R"({"id":"n1","kind":"imageGenerator"})"));
		TestEqual(TEXT("a node with no run fields is idle"), State.Status, EUnrealCanvasNodeStatus::Idle);
		TestTrue(TEXT("...and reports nothing worth showing"), State.IsIdle());
		TestFalse(TEXT("...and is not running"), State.IsRunning());
		TestEqual(TEXT("...and reports as \"idle\" even though the field was absent"),
			State.StatusText(), FString(TEXT("idle")));
	}

	// Both busy statuses, because a caller that tests only for "running" silently stops showing a
	// realtime node as active -- which is the drift the web wrote isNodeRunning to prevent.
	TestTrue(TEXT("running is busy"),
		FromJson(*this, TEXT(R"({"status":"running"})")).IsRunning());
	TestTrue(TEXT("streaming is busy too"),
		FromJson(*this, TEXT(R"({"status":"streaming"})")).IsRunning());
	TestFalse(TEXT("done is not busy"),
		FromJson(*this, TEXT(R"({"status":"done"})")).IsRunning());
	TestFalse(TEXT("error is not busy"),
		FromJson(*this, TEXT(R"({"status":"error"})")).IsRunning());

	// An unrecognised status must render as the safe state, and must still be reportable as itself:
	// "idle" would hide the fact that this build and that document disagree about the vocabulary.
	{
		const FUnrealCanvasNodeRunState State = FromJson(*this, TEXT(R"({"status":"reticulating"})"));
		TestFalse(TEXT("an unknown status does not draw a spinner"), State.IsRunning());
		TestEqual(TEXT("...but is reported verbatim"), State.StatusText(), FString(TEXT("reticulating")));
	}

	// `progress: null` is how the web spells "running, but this provider reports no progress". Unset
	// and 0.0 are different pictures -- a shimmer versus an empty determinate bar -- so a parser that
	// collapsed null to 0 would replace one with the other.
	{
		const FUnrealCanvasNodeRunState Null = FromJson(*this, TEXT(R"({"status":"running","progress":null})"));
		TestFalse(TEXT("progress:null is indeterminate, not zero"), Null.Progress.IsSet());
		TestEqual(TEXT("...so there is no percentage to draw"), Null.ProgressText(), FString());

		const FUnrealCanvasNodeRunState Zero = FromJson(*this, TEXT(R"({"status":"running","progress":0})"));
		TestTrue(TEXT("progress:0 is a real value"), Zero.Progress.IsSet());
		TestEqual(TEXT("...and draws as 0%"), Zero.ProgressText(), FString(TEXT("0%")));
	}

	{
		const FUnrealCanvasNodeRunState State = FromJson(*this, TEXT(
			R"({"status":"error","errorMessage":"provider returned 500","runDuration":4321})"));
		TestTrue(TEXT("an errored node reports the failure"), State.IsError());
		TestEqual(TEXT("...with the message the run left"), State.ErrorMessage, FString(TEXT("provider returned 500")));
		TestFalse(TEXT("...and is not idle, so the body can say why it is empty"), State.IsIdle());
		TestEqual(TEXT("...and keeps the duration for the panel that shows history"), State.RunDurationMs, 4321.0);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasNodeRunStateGatesTest, "UnrealCanvas.NodeRunState.Gates", UnrealCanvasTest::Flags)

bool FUnrealCanvasNodeRunStateGatesTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasRunStateTest;

	// THE corpus case, verbatim: idle, and still carrying a progress and a status message from a run
	// that ended without clearing them. Three real nodes look exactly like this.
	{
		const FUnrealCanvasNodeRunState Stale = FromJson(*this, TEXT(
			R"({"status":"idle","progress":0.89,"statusMessage":"Generating…","runStartedAt":1700000000000})"));
		TestEqual(TEXT("a stale progress on an idle node draws nothing"), Stale.ProgressText(), FString());
		TestEqual(TEXT("...and neither does its timer"),
			Stale.ElapsedText(FUnrealCanvasNodeRunState::NowMs()), FString());
		TestTrue(TEXT("...though the fields are still readable, because the panel that shows history wants them"),
			Stale.Progress.IsSet() && !Stale.StatusMessage.IsEmpty());
	}

	// Live-only timer: the moment a run ends the timer clears, and the duration surfaces
	// somewhere else. A completed node showing "1:12" reads as still going.
	{
		const double Start = 1700000000000.0;
		FUnrealCanvasNodeRunState Running;
		Running.Status = EUnrealCanvasNodeStatus::Running;
		Running.RunStartedAtMs = Start;
		TestEqual(TEXT("a running node counts up from its start"),
			Running.ElapsedText(Start + 72500.0), FString(TEXT("1:12")));

		FUnrealCanvasNodeRunState Done = Running;
		Done.Status = EUnrealCanvasNodeStatus::Done;
		Done.RunDurationMs = 72500.0;
		TestEqual(TEXT("a finished node shows no timer"), Done.ElapsedText(Start + 72500.0), FString());
	}

	// A running node with no start time is a real case (an older build wrote no runStartedAt), and
	// "0:00" counted from now would be a confident lie that never advances.
	{
		FUnrealCanvasNodeRunState Running;
		Running.Status = EUnrealCanvasNodeStatus::Running;
		TestEqual(TEXT("a running node with no start time shows no timer rather than 0:00"),
			Running.ElapsedText(FUnrealCanvasNodeRunState::NowMs()), FString());
	}

	TestEqual(TEXT("the minute rolls over with the second, not before"),
		FUnrealCanvasNodeRunState::FormatElapsed(59999.0), FString(TEXT("0:59")));
	TestEqual(TEXT("...and then reads 1:00"), FUnrealCanvasNodeRunState::FormatElapsed(60000.0), FString(TEXT("1:00")));
	TestEqual(TEXT("seconds are zero-padded, as m:ss"), FUnrealCanvasNodeRunState::FormatElapsed(65000.0), FString(TEXT("1:05")));
	TestEqual(TEXT("minutes are uncapped -- a mesh generation runs for hours"),
		FUnrealCanvasNodeRunState::FormatElapsed(3 * 3600 * 1000.0), FString(TEXT("180:00")));
	TestEqual(TEXT("a negative elapsed (clock skew) reads 0:00, not a minus sign"),
		FUnrealCanvasNodeRunState::FormatElapsed(-5000.0), FString(TEXT("0:00")));

	// Rounded, not truncated: 0.999 is 100%, not 99%. The web notes the same reason for Math.round.
	{
		FUnrealCanvasNodeRunState State;
		State.Status = EUnrealCanvasNodeStatus::Running;
		State.Progress = 0.999f;
		TestEqual(TEXT("0.999 reads as 100%, not 99%"), State.ProgressText(), FString(TEXT("100%")));
		State.Progress = 0.4249f;
		TestEqual(TEXT("...and 0.4249 as 42%"), State.ProgressText(), FString(TEXT("42%")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRunStateStoreTest, "UnrealCanvas.NodeRunState.Store", UnrealCanvasTest::Flags)

bool FUnrealCanvasRunStateStoreTest::RunTest(const FString& Parameters)
{
	FUnrealCanvasRunStateStore& Store = FUnrealCanvasRunStateStore::Get();
	Store.ClearAll();

	int32 Notifications = 0;
	const FDelegateHandle Handle = Store.OnChanged().AddLambda([&Notifications] { ++Notifications; });

	const FUnrealCanvasRunKey Root{ TEXT("canvas-root"), TEXT("node-a") };
	const FUnrealCanvasRunKey Deep{ TEXT("canvas-grandchild"), TEXT("node-z") };

	FUnrealCanvasNodeRunState Running;
	Running.Status = EUnrealCanvasNodeStatus::Running;
	Running.RunStartedAtMs = 1000.0;
	Running.Progress = 0.25f;

	Store.Set(Root, Running);
	TestEqual(TEXT("a live state is found by its canvas-qualified key"),
		Store.Find(Root) ? Store.Find(Root)->Status : EUnrealCanvasNodeStatus::Idle, EUnrealCanvasNodeStatus::Running);
	TestNull(TEXT("the same node id on another canvas is a different node"),
		Store.Find(FUnrealCanvasRunKey{ TEXT("canvas-other"), TEXT("node-a") }));
	TestTrue(TEXT("its own canvas counts as running"), Store.IsCanvasRunning(TEXT("canvas-root")));
	TestEqual(TEXT("a change notifies once"), Notifications, 1);

	// The container-node question, at depth, with no child document loaded. This is the whole reason
	// Set takes a path: the web walks the child canvas in its store, and Slate cannot -- child
	// documents are fetched lazily, so walking them to answer "is anything happening in there" would
	// be a fetch per container per canvas open.
	{
		FUnrealCanvasNodeRunState DeepRunning;
		DeepRunning.Status = EUnrealCanvasNodeStatus::Running;
		DeepRunning.RunStartedAtMs = 500.0;
		Store.Set(Deep, DeepRunning, { TEXT("canvas-root"), TEXT("canvas-child"), TEXT("canvas-grandchild") });

		TestTrue(TEXT("every canvas on the path counts as running"),
			Store.IsCanvasRunning(TEXT("canvas-child")) && Store.IsCanvasRunning(TEXT("canvas-grandchild")));
		TestFalse(TEXT("a canvas that is not on the path does not"), Store.IsCanvasRunning(TEXT("canvas-sibling")));
		TestEqual(TEXT("a container's timer starts with the earliest run under it"),
			Store.GetCanvasRunStartedAtMs(TEXT("canvas-root")), 500.0);
	}

	// The failure mode counting exists to prevent: repeated updates for one run must not accumulate,
	// or the last release leaves a container lit with nothing running in it.
	{
		FUnrealCanvasNodeRunState Progressed;
		Progressed.Status = EUnrealCanvasNodeStatus::Running;
		Progressed.RunStartedAtMs = 1000.0;
		Progressed.Progress = 0.5f;
		Store.Set(Root, Progressed);
		Store.Set(Root, Progressed);
		Store.Set(Root, Progressed);

		FUnrealCanvasNodeRunState Done;
		Done.Status = EUnrealCanvasNodeStatus::Done;
		Store.Set(Root, Done);
		TestTrue(TEXT("the root is still running because of the node nested under it"),
			Store.IsCanvasRunning(TEXT("canvas-root")));

		Store.Clear(Deep);
		TestFalse(TEXT("...and stops the moment that one is cleared, however many updates it took"),
			Store.IsCanvasRunning(TEXT("canvas-root")));
		TestFalse(TEXT("...at every level of the path"), Store.IsCanvasRunning(TEXT("canvas-child")));
	}

	// A duplicated canvas in the path (a caller that ends the path with the key's own canvas, which is
	// the natural way to write it) must count once, for the same reason.
	{
		FUnrealCanvasNodeRunState Nested;
		Nested.Status = EUnrealCanvasNodeStatus::Running;
		Store.Set(Deep, Nested, { TEXT("canvas-root"), TEXT("canvas-grandchild") });
		Store.Clear(Deep);
		TestFalse(TEXT("a path that repeats the node's own canvas still releases cleanly"),
			Store.IsCanvasRunning(TEXT("canvas-grandchild")));
	}

	// An idle state is a removal, not an entry: keeping "not running, nothing wrong" would shadow the
	// document's own record of the last run for no gain.
	{
		FUnrealCanvasNodeRunState Idle;
		Store.Set(Root, Idle);
		TestNull(TEXT("setting a node idle hands it back to its document"), Store.Find(Root));

		FUnrealCanvasNodeRunState Failed;
		Failed.Status = EUnrealCanvasNodeStatus::Error;
		Failed.ErrorMessage = TEXT("provider returned 500");
		Store.Set(Root, Failed);
		TestNotNull(TEXT("an error is kept, though it is not running"), Store.Find(Root));
		TestFalse(TEXT("...and does not make its canvas count as running"), Store.IsCanvasRunning(TEXT("canvas-root")));
	}

	Store.OnChanged().Remove(Handle);
	Store.ClearAll();
	TestEqual(TEXT("clearing everything leaves nothing"), Store.Num(), 0);
	TestFalse(TEXT("...and no canvas running"), Store.IsCanvasRunning(TEXT("canvas-root")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
