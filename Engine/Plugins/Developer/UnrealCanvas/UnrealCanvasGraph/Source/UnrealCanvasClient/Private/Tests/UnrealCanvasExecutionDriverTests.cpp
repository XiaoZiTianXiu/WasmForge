// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasExecutionDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "UnrealCanvasRunRequest.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * The parts of the execution driver that can be proven with no server.
 *
 * The driver is network glue and most of it can only be honestly checked against a running
 * server. The exceptions are the ones that fail *silently*, and each is on the boundary
 * where a Canvas characteristic meets the result:
 *
 *  - **Reading a stored result document.** A Canvas node gets its file from
 *    `metadata._outputValues`. A field renamed on the Rust side does not throw here; it produces a
 *    node that generated an image and renders empty, which is indistinguishable from a provider
 *    that returned nothing.
 *
 *  - **Claiming a finished execution's outputs.** This is the step that costs money to get wrong.
 *    `outputs` arrives exactly once, on the `done` event, and the result document a version records
 *    is minted from it here -- so a misread is a generation the provider has already billed for,
 *    written to disk, and that the node reports as a failure.
 *
 *  - **Refusing a request that cannot be dispatched.** A caller waiting on OnDone must never be left
 *    waiting on a run that was never started -- inside a Canvas Execute that is a nested task event
 *    that never triggers, i.e. a graph evaluation wedged forever.
 */
namespace UnrealCanvasExecutionDriverTest
{
	TSharedPtr<FJsonObject> ParseObject(FAutomationTestBase& Test, const TCHAR* Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(FString(Json));
		if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
		{
			Test.AddError(FString::Printf(TEXT("test fixture is not valid JSON: %s"), Json));
		}
		return Object;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasExecutionDriverParseResultTest, "UnrealCanvas.ExecutionDriver.ParseResult", UnrealCanvasTest::Flags)

bool FUnrealCanvasExecutionDriverParseResultTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasExecutionDriverTest;

	// One reply carrying every shape the route actually emits: a scalar media pin, a multi-value pin
	// (`frames`), a literal text pin, and the pin-ID-keyed hash map that does NOT agree with the
	// pin-NAME-keyed value map. The junk entry is there because a null in `_outputValues` must not
	// become an empty path some downstream node then tries to open.
	const TSharedPtr<FJsonObject> Result = ParseObject(*this, TEXT(R"JSON(
{
  "id": "res-42",
  "timestamp": 1750000000000,
  "files": ["cache/cnv/node/res-42/image.png"],
  "metadata": {
    "_outputValues": {
      "image": "D:/store/index/cnv/node/res-42/image.png",
      "frames": [
        "D:/store/index/cnv/node/res-42/frame-1.png",
        "D:/store/index/cnv/node/res-42/frame-2.png"
      ],
      "prompt": "a red apple",
      "broken": null
    },
    "_contentHashes": { "p-out": "a1b2c3", "p-frames": "d4e5f6" },
    "_executionParams": { "prompt": "a red apple" },
    "executionId": "exec-1"
  }
}
)JSON"));

	FUnrealCanvasExecutionOutcome Outcome;
	FUnrealCanvasExecutionOutcome::ParseResultDocument(Result, Outcome);

	TestEqual(TEXT("every pin with a usable value is carried"), Outcome.OutputValues.Num(), 4);
	TestEqual(TEXT("a scalar media pin resolves to its absolute path"),
		Outcome.FindOutput(TEXT("image")), FString(TEXT("D:/store/index/cnv/node/res-42/image.png")));

	// The whole point of the array shape: a multi-output run has to keep all of them, and FindOutput
	// answering with the first must not be the only way to see them.
	const TArray<FString>* Frames = Outcome.OutputValues.Find(TEXT("frames"));
	if (TestNotNull(TEXT("a multi-value pin is present"), Frames))
	{
		TestEqual(TEXT("both frames survive"), Frames->Num(), 2);
		TestEqual(TEXT("FindOutput takes the first"), Outcome.FindOutput(TEXT("frames")), (*Frames)[0]);
	}

	// A text output is a value, not a path, and nothing here may try to tell them apart -- that is a
	// decision for whoever consumes the pin, from the pin's own type.
	TestEqual(TEXT("a literal text output is kept verbatim"),
		Outcome.FindOutput(TEXT("prompt")), FString(TEXT("a red apple")));

	const TArray<FString>* Broken = Outcome.OutputValues.Find(TEXT("broken"));
	if (TestNotNull(TEXT("an unreadable pin is present but empty, never a phantom path"), Broken))
	{
		TestEqual(TEXT("nothing was invented for it"), Broken->Num(), 0);
	}
	TestEqual(TEXT("FindOutput on an unreadable pin is empty"), Outcome.FindOutput(TEXT("broken")), FString());

	// Keyed by pin ID where the values are keyed by pin NAME. Asserting the asymmetry, because the
	// obvious "fix" -- one map keyed one way -- is the bug.
	TestEqual(TEXT("hashes are keyed by pin id"), Outcome.ContentHashes.Num(), 2);
	const FString* Hash = Outcome.ContentHashes.Find(TEXT("p-out"));
	if (TestNotNull(TEXT("the output pin's hash is present"), Hash))
	{
		TestEqual(TEXT("the hash is carried whole"), *Hash, FString(TEXT("a1b2c3")));
	}
	TestNull(TEXT("no hash is invented under a pin NAME"), Outcome.ContentHashes.Find(TEXT("image")));

	TestEqual(TEXT("FindOutput on a pin that does not exist is empty"),
		Outcome.FindOutput(TEXT("nope")), FString());

	// A reply with no metadata at all is a server that changed shape, not a crash: parse to nothing.
	FUnrealCanvasExecutionOutcome Empty;
	Empty.OutputValues.Add(TEXT("stale"), { TEXT("x") });
	FUnrealCanvasExecutionOutcome::ParseResultDocument(ParseObject(*this, TEXT(R"JSON({"id":"r"})JSON")), Empty);
	TestEqual(TEXT("a reply with no metadata parses to nothing"), Empty.OutputValues.Num(), 0);

	FUnrealCanvasExecutionOutcome Null;
	FUnrealCanvasExecutionOutcome::ParseResultDocument(nullptr, Null);
	TestEqual(TEXT("a null reply parses to nothing rather than crashing"), Null.OutputValues.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasExecutionDriverClaimTest, "UnrealCanvas.ExecutionDriver.ClaimOutputs", UnrealCanvasTest::Flags)

bool FUnrealCanvasExecutionDriverClaimTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasExecutionDriverTest;

	// The request side of the mapping: what THIS node calls the pin it wants each schema key on.
	// Nothing on the wire carries it -- `outputs` is keyed by the schema's own vocabulary -- so the
	// join happens here or not at all.
	FUnrealCanvasRunRequest Request;
	Request.OutputPins.Add({ TEXT("image"), TEXT("p-out"), TEXT("Result") });
	Request.Params = ParseObject(*this, TEXT(R"JSON({"prompt":"a red apple"})JSON"));

	// An attach stream as the server actually writes one: the events that were already in flight
	// replayed ahead of the terminal one. The last word is the one that counts, and a reader that
	// stopped at the first `data:` would take a progress payload for the result.
	const FString Stream = TEXT(
		"event: state\n"
		"data: {\"execution_id\":\"exec-1\",\"status\":\"running\",\"progress\":0.5}\n"
		"\n"
		"event: done\n"
		"data: {\"execution_id\":\"exec-1\",\"outputs\":{\"image\":\"D:/dl/a.png\",\"seed\":\"12345\"}}\n"
		"\n");

	FUnrealCanvasExecutionOutcome Outcome;
	const bool bClaimed = FUnrealCanvasExecutionOutcome::ParseExecutionStream(Stream, Request, TEXT("exec-1"), Outcome);

	if (TestTrue(TEXT("a done event with outputs is a claim"), bClaimed))
	{
		TestEqual(TEXT("the schema key lands on the pin NAME the request asked for"),
			Outcome.FindOutput(TEXT("Result")), FString(TEXT("D:/dl/a.png")));
		TestEqual(TEXT("and not under the schema key"), Outcome.FindOutput(TEXT("image")), FString());

		// A key nobody asked for is paid for either way. Showing it under an unexpected name is a
		// visibly wrong answer; dropping it is an invisible one.
		TestEqual(TEXT("an unclaimed key is kept under its own name"),
			Outcome.FindOutput(TEXT("seed")), FString(TEXT("12345")));
	}

	// ── The minted document ──
	// No route mints one: `outputs` is the whole of what an execution hands back, and the
	// `{id, timestamp, files[], metadata{}}` shape a canvas version records is built here. It has to
	// read back through the same parser the web's own documents go through, or an artifact this
	// produces opens empty a session later.
	if (TestTrue(TEXT("a result document was minted"), Outcome.Result.IsValid()))
	{
		TestFalse(TEXT("with an id"), Outcome.Result->GetStringField(TEXT("id")).IsEmpty());
		TestTrue(TEXT("and a timestamp"), Outcome.Result->GetNumberField(TEXT("timestamp")) > 0.0);

		// `files` is the media half only. A literal like the seed above is a value, not a path, and a
		// downstream reader handed it in a list of files would try to open it.
		const TArray<TSharedPtr<FJsonValue>>* Files = nullptr;
		if (TestTrue(TEXT("files is present"), Outcome.Result->TryGetArrayField(TEXT("files"), Files)) && Files)
		{
			TestEqual(TEXT("only the media value is a file"), Files->Num(), 1);
			if (Files->Num() == 1)
			{
				TestEqual(TEXT("and it is the image"), (*Files)[0]->AsString(), FString(TEXT("D:/dl/a.png")));
			}
		}

		FUnrealCanvasExecutionOutcome RoundTrip;
		FUnrealCanvasExecutionOutcome::ParseResultDocument(Outcome.Result, RoundTrip);
		TestEqual(TEXT("the minted document parses back to the same pin"),
			RoundTrip.FindOutput(TEXT("Result")), FString(TEXT("D:/dl/a.png")));

		const TSharedPtr<FJsonObject>* Metadata = nullptr;
		if (TestTrue(TEXT("metadata is present"), Outcome.Result->TryGetObjectField(TEXT("metadata"), Metadata)) && Metadata)
		{
			TestEqual(TEXT("the execution is named, so the version can be traced back to a run"),
				(*Metadata)->GetStringField(TEXT("executionId")), FString(TEXT("exec-1")));
			TestTrue(TEXT("and what it was run with is kept, so the version survives editing the node"),
				(*Metadata)->HasField(TEXT("_executionParams")));
		}
	}

	// A multi-value pin stays an array; a single value stays a scalar. Both shapes are what the web
	// writes, and ParseResultDocument reads both -- so this asserts the shape, not just the values.
	{
		FUnrealCanvasRunRequest Multi;
		Multi.OutputPins.Add({ TEXT("image"), TEXT("p-out"), TEXT("Result") });

		FUnrealCanvasExecutionOutcome Frames;
		const bool bBuilt = FUnrealCanvasExecutionOutcome::BuildFromOutputs(
			ParseObject(*this, TEXT(R"JSON({"image":["D:/dl/a.png","D:/dl/b.png","D:/dl/a.png"]})JSON")),
			Multi, TEXT("exec-2"), Frames);

		if (TestTrue(TEXT("a multi-output run claims"), bBuilt))
		{
			const TArray<FString>* Values = Frames.OutputValues.Find(TEXT("Result"));
			if (TestNotNull(TEXT("all values land on the one pin"), Values))
			{
				TestEqual(TEXT("including the repeat -- the run produced it"), Values->Num(), 3);
			}

			// Deduped, because `files` is a set of artifacts and the same path twice is one file.
			const TArray<TSharedPtr<FJsonValue>>* Files = nullptr;
			if (Frames.Result.IsValid() && Frames.Result->TryGetArrayField(TEXT("files"), Files) && Files)
			{
				TestEqual(TEXT("but files carries each path once"), Files->Num(), 2);
			}
		}
	}

	// ── The four ways it does not claim ──
	// Every one of these must be distinguishable from a claim, because the caller's reason to tell
	// them apart is that a failed claim must NOT be acked: the outputs are still on the server, and
	// acking is the one action that makes them unrecoverable.

	FUnrealCanvasExecutionOutcome Failed;
	TestFalse(TEXT("an error event is not a claim"),
		FUnrealCanvasExecutionOutcome::ParseExecutionStream(
			TEXT("event: error\ndata: {\"execution_id\":\"e\",\"message\":\"provider said no\"}\n\n"),
			Request, TEXT("e"), Failed));
	TestEqual(TEXT("and the provider's own words reach the user"),
		Failed.Error.ToString(), FString(TEXT("provider said no")));

	FUnrealCanvasExecutionOutcome Cut;
	TestFalse(TEXT("a stream cut before it went terminal is not a claim"),
		FUnrealCanvasExecutionOutcome::ParseExecutionStream(
			TEXT("event: state\ndata: {\"status\":\"running\"}\n\n"), Request, TEXT("e"), Cut));
	TestFalse(TEXT("with a reason that says the result may still be waiting"), Cut.Error.IsEmpty());

	FUnrealCanvasExecutionOutcome Garbled;
	TestFalse(TEXT("a done event whose payload will not parse is not a claim"),
		FUnrealCanvasExecutionOutcome::ParseExecutionStream(
			TEXT("event: done\ndata: not json\n\n"), Request, TEXT("e"), Garbled));
	TestFalse(TEXT("with a reason"), Garbled.Error.IsEmpty());

	FUnrealCanvasExecutionOutcome NoOutputs;
	TestFalse(TEXT("a done event that describes no outputs is not a claim"),
		FUnrealCanvasExecutionOutcome::ParseExecutionStream(
			TEXT("event: done\ndata: {\"execution_id\":\"e\"}\n\n"), Request, TEXT("e"), NoOutputs));
	TestFalse(TEXT("with a reason"), NoOutputs.Error.IsEmpty());

	// An outputs object that is present but says nothing is the same nothing as no outputs at all.
	FUnrealCanvasExecutionOutcome Hollow;
	TestFalse(TEXT("an empty outputs object is not a claim"),
		FUnrealCanvasExecutionOutcome::BuildFromOutputs(
			ParseObject(*this, TEXT(R"JSON({})JSON")), Request, TEXT("e"), Hollow));
	TestFalse(TEXT("nor is a null one, and it does not crash"),
		FUnrealCanvasExecutionOutcome::BuildFromOutputs(nullptr, Request, TEXT("e"), Hollow));
	TestFalse(TEXT("with a reason"), Hollow.Error.IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasExecutionDriverRefusalTest, "UnrealCanvas.ExecutionDriver.RefusesUndispatchableRequest", UnrealCanvasTest::Flags)

bool FUnrealCanvasExecutionDriverRefusalTest::RunTest(const FString& Parameters)
{
	// A request naming no schema. The failure this guards is not "it dispatched something bad" -- it
	// is a caller left waiting forever, which inside a Canvas Execute is a nested task event that
	// never triggers and an evaluation that never ends.
	const int32 ActiveBefore = FUnrealCanvasExecutionDriver::NumActive();

	int32 DoneCount = 0;
	bool bReportedSuccess = true;
	bool bReportedCancelled = true;
	FText ReportedError;

	FUnrealCanvasExecutionCallbacks Callbacks;
	Callbacks.OnDone = [&](const FUnrealCanvasExecutionOutcome& Outcome)
	{
		++DoneCount;
		bReportedSuccess = Outcome.bSuccess;
		bReportedCancelled = Outcome.bCancelled;
		ReportedError = Outcome.Error;
	};

	TSharedRef<FUnrealCanvasExecutionDriver> Driver = FUnrealCanvasExecutionDriver::Start(FUnrealCanvasRunRequest(), MoveTemp(Callbacks));

	TestEqual(TEXT("the caller is told exactly once, without waiting for a poll"), DoneCount, 1);
	TestFalse(TEXT("and told it failed"), bReportedSuccess);
	TestFalse(TEXT("a refusal is not a cancellation"), bReportedCancelled);
	TestFalse(TEXT("with a reason in it"), ReportedError.IsEmpty());
	TestTrue(TEXT("the driver is finished"), Driver->IsFinished());

	// Nothing was tracked, so nothing is left polling a server for an execution that never existed.
	TestEqual(TEXT("no run was left in flight"), FUnrealCanvasExecutionDriver::NumActive(), ActiveBefore);

	// Cancelling something already finished is a no-op, not a second completion.
	Driver->Cancel();
	TestEqual(TEXT("cancelling a finished driver reports nothing"), DoneCount, 1);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
