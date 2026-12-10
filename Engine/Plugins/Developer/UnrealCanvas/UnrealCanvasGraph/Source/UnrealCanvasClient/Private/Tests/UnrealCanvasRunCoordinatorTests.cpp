// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasRunCoordinator.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "UnrealCanvasBoardContainer.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasTestFlags.h"
#include "UnrealCanvasTestSave.h"
#include "Tests/UnrealCanvasTestContainer.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * The two halves of the run coordinator that can be proven without a server.
 *
 * The coordinator itself is network glue -- dispatch, poll, persist, ack -- and there is no honest
 * way to assert it here. What CAN be asserted, and is worth far more, is the pair of pure mappings
 * on either end of that glue, because both fail silently:
 *
 *  - **Reading the executions list.** This is the only channel between a running generation and the
 *    editor (attach answers with SSE, which UE's HTTP client cannot read). A field renamed on the
 *    Rust side does not throw here; it produces a node that sits at "queued" forever, or a red chip
 *    with no reason in it. The `poll_status` and `message` fields exist on that route specifically
 *    for this client, so they are the ones most likely to drift.
 *
 *  - **Writing the version back.** This is the step that decides whether a finished generation is
 *    visible at all. Getting it wrong looks exactly like a generation that produced nothing -- the
 *    files are on disk, the index entry is written, and the node still renders empty.
 *
 * Both are static, so neither test touches HTTP, a ticker, or the run-state store.
 */
namespace UnrealCanvasRunCoordinatorTest
{
	/** A canvas held in a string. Test-local for the same reason the document model's own tests keep
	 *  one: nothing here may touch a disk, so any difference is the write-back's. */
	// The in-memory document backend, shared by every headless suite in this module. Was a copy here,
	// and in four other test files; see UnrealCanvasTestContainer.h on why five of them accumulated.
	using UnrealCanvasTest::FMemoryContainer;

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

	/** The node under test carries the run leftovers a previous failure stranded on it, because that
	 *  is the case the write-back has to clean up and the one no fresh node would reveal. */
	const TCHAR* const CanvasWithStaleError = TEXT(R"JSON(
{
  "id": "cnv-run",
  "nodes": [
    {
      "id": "img-1",
      "kind": "imageGenerator",
      "status": "error",
      "errorMessage": "provider rate limit",
      "progress": 0.89,
      "statusMessage": "Generating…",
      "params": { "prompt": "a duck" },
      "results": [],
      "activeResultIndex": -1,
      "versions": [
        { "id": "v-old", "type": "result", "timestamp": 1, "files": ["old.png"] }
      ],
      "activeVersionIndex": 0
    },
    {
      "id": "fresh-1",
      "kind": "imageGenerator",
      "status": "idle",
      "params": {},
      "results": [],
      "activeResultIndex": -1,
      "versions": [],
      "activeVersionIndex": -1
    }
  ],
  "edges": []
}
)JSON");

	/** A result document, as a version records it. No route hands one back -- an execution's `outputs`
	 *  is the whole of what the server says, and this shape is minted client-side -- so it is written
	 *  here at its widest: `thumbnail` and `bodyPreview` are what the WEB writes and this client does
	 *  not, and the coordinator has to carry a document from either author through untouched. Note
	 *  `metadata` -- keys the version must not drop, and the web keeps adding to them. */
	const TCHAR* const ResultDocument = TEXT(R"JSON(
{
  "id": "res-42",
  "timestamp": 1750000000000,
  "files": ["cache/cnv-run/img-1/res-42/image.png"],
  "thumbnail": "data:image/png;base64,AAAA",
  "bodyPreview": "data:image/png;base64,BBBB",
  "metadata": {
    "_outputValues": { "Image": "cache/cnv-run/img-1/res-42/image.png" },
    "_contentHashes": { "p-out": "sha256:abc" },
    "_executionParams": { "prompt": "a duck" },
    "executionId": "exec-1"
  }
}
)JSON");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRunCoordinatorParseListTest, "UnrealCanvas.RunCoordinator.ParseList", UnrealCanvasTest::Flags)

bool FUnrealCanvasRunCoordinatorParseListTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasRunCoordinatorTest;

	// The three states the registry publishes, in one payload, plus the two rows a client has to
	// survive: an entry with no id (unmatchable, so unusable) and a running entry with no progress
	// (the common case -- most schemas report none).
	const TSharedPtr<FJsonObject> Payload = ParseObject(*this, TEXT(R"JSON(
{
  "executions": [
    {
      "execution_id": "e-run",
      "canvas_id": "cnv-1",
      "node_id": "img-1",
      "schema_id": "pk-nano-banana",
      "fingerprint": "fp-1",
      "status": "running",
      "progress": 0.25,
      "poll_status": "in_progress",
      "created_at_ms": 1750000000000
    },
    {
      "execution_id": "e-queued",
      "canvas_id": "cnv-1",
      "node_id": "img-2",
      "schema_id": "pk-nano-banana",
      "status": "running",
      "poll_status": "queued",
      "created_at_ms": 1750000000001
    },
    {
      "execution_id": "e-done",
      "canvas_id": "cnv-1",
      "node_id": "img-3",
      "schema_id": "pk-nano-banana",
      "status": "done",
      "created_at_ms": 1750000000002
    },
    {
      "execution_id": "e-failed",
      "canvas_id": "cnv-1",
      "node_id": "img-4",
      "schema_id": "pk-nano-banana",
      "status": "failed",
      "message": "provider rate limit",
      "created_at_ms": 1750000000003
    },
    { "canvas_id": "cnv-1", "status": "running" }
  ]
}
)JSON"));

	TArray<FUnrealCanvasExecutionSummary> Summaries;
	FText Error;
	if (!TestTrue(TEXT("the list parses"), FUnrealCanvasExecutionSummary::ParseList(Payload, Summaries, Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	// Four, not five: the idless row is dropped rather than failing the parse, because one malformed
	// entry must not blind the coordinator to every other execution in flight.
	if (!TestEqual(TEXT("the four addressable executions survive and the idless one is dropped"), Summaries.Num(), 4))
	{
		return false;
	}

	TestEqual(TEXT("execution id"), Summaries[0].ExecutionId, FString(TEXT("e-run")));
	TestEqual(TEXT("node id"), Summaries[0].NodeId, FString(TEXT("img-1")));
	TestEqual(TEXT("schema id"), Summaries[0].SchemaId, FString(TEXT("pk-nano-banana")));
	TestEqual(TEXT("fingerprint -- the only thing that says this is the run I started"),
		Summaries[0].Fingerprint, FString(TEXT("fp-1")));
	TestTrue(TEXT("progress is read"), Summaries[0].Progress.IsSet());
	TestEqual(TEXT("...as reported"), Summaries[0].Progress.Get(0.f), 0.25f, 0.0001f);
	TestEqual(TEXT("the provider's phase is read"), Summaries[0].PollStatus, FString(TEXT("in_progress")));
	TestFalse(TEXT("a running execution is not terminal"), Summaries[0].IsTerminal());

	// Unset and 0 are genuinely different -- one draws a shimmer, the other a determinate bar at the
	// start. A parser that defaulted the field to 0 would turn every indeterminate schema into a bar
	// that never moves.
	TestFalse(TEXT("an omitted progress stays unset rather than defaulting to 0"), Summaries[1].Progress.IsSet());
	TestEqual(TEXT("a queued job still has a phase to show"), Summaries[1].PollStatus, FString(TEXT("queued")));

	TestTrue(TEXT("done is done"), Summaries[2].IsDone());
	TestTrue(TEXT("...and terminal"), Summaries[2].IsTerminal());

	TestTrue(TEXT("failed is failed"), Summaries[3].IsFailed());
	TestEqual(TEXT("...and carries why, which is the whole reason the field was added to the route"),
		Summaries[3].Message, FString(TEXT("provider rate limit")));

	// Failure modes of the payload itself. Both matter: a 2xx with the wrong shape is what a route
	// rename looks like from here, and it must not be mistaken for "nothing is running".
	{
		TArray<FUnrealCanvasExecutionSummary> Empty;
		FText ShapeError;
		TestFalse(TEXT("a payload with no `executions` array is refused, not read as an empty list"),
			FUnrealCanvasExecutionSummary::ParseList(ParseObject(*this, TEXT(R"({"ok":true})")), Empty, ShapeError));
		TestFalse(TEXT("...and says so"), ShapeError.IsEmpty());

		TestFalse(TEXT("a null body is refused"),
			FUnrealCanvasExecutionSummary::ParseList(nullptr, Empty, ShapeError));
	}

	// An empty list is a legitimate answer and must parse: it is what the server says when nothing is
	// running, which is most of the time.
	{
		TArray<FUnrealCanvasExecutionSummary> None;
		FText NoError;
		TestTrue(TEXT("an empty list parses"),
			FUnrealCanvasExecutionSummary::ParseList(ParseObject(*this, TEXT(R"({"executions":[]})")), None, NoError));
		TestEqual(TEXT("...as nothing running"), None.Num(), 0);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRunCoordinatorRunStateTest, "UnrealCanvas.RunCoordinator.RunState", UnrealCanvasTest::Flags)

bool FUnrealCanvasRunCoordinatorRunStateTest::RunTest(const FString& Parameters)
{
	// A summary -> what the node draws. The gates asserted here are the same running-first gates the
	// document path has, and for the same reason: every derived readout must answer empty unless the
	// node is actually running.
	{
		FUnrealCanvasExecutionSummary Summary;
		Summary.Status = TEXT("running");
		Summary.Progress = 0.42f;
		Summary.PollStatus = TEXT("in_progress");

		const FUnrealCanvasNodeRunState State = Summary.ToRunState(1000.0);
		TestTrue(TEXT("a running execution is running"), State.IsRunning());
		TestEqual(TEXT("progress reaches the chip"), State.ProgressText(), FString(TEXT("42%")));
		TestEqual(TEXT("so does the provider's phase"), State.StatusMessage, FString(TEXT("in_progress")));
		TestEqual(TEXT("the start time is the caller's, not the registry's"), State.RunStartedAtMs, 1000.0);
		TestEqual(TEXT("a known status keeps ONE vocabulary on the state channel"),
			State.StatusText(), FString(TEXT("running")));
	}

	{
		FUnrealCanvasExecutionSummary Summary;
		Summary.Status = TEXT("done");
		// Deliberately stale: a provider that reported 0.9 and then finished must not leave "90%" on
		// a node that is no longer running. The gate lives in FUnrealCanvasNodeRunState; this proves the
		// mapping does not route around it.
		Summary.Progress = 0.9f;
		Summary.PollStatus = TEXT("finalizing");

		const FUnrealCanvasNodeRunState State = Summary.ToRunState(0.0);
		TestFalse(TEXT("a done execution is not running"), State.IsRunning());
		TestEqual(TEXT("...and shows no leftover percentage"), State.ProgressText(), FString());
		TestEqual(TEXT("...and no leftover phase"), State.StatusMessage, FString());
		TestEqual(TEXT("...and reports as done"), State.StatusText(), FString(TEXT("done")));
	}

	{
		FUnrealCanvasExecutionSummary Summary;
		Summary.Status = TEXT("failed");
		Summary.Message = TEXT("provider rate limit");

		const FUnrealCanvasNodeRunState State = Summary.ToRunState(0.0);
		TestTrue(TEXT("a failed execution is an error"), State.IsError());
		TestEqual(TEXT("...carrying the reason, so the red chip is not empty"),
			State.ErrorMessage, FString(TEXT("provider rate limit")));
		// The route says "failed"; the web's node vocabulary says "error". The state channel keeps the
		// web's, because two spellings of one state is how a harness assertion silently stops matching.
		TestEqual(TEXT("...reported in the web's vocabulary, not the route's"),
			State.StatusText(), FString(TEXT("error")));
	}

	{
		// A status this build has never heard of. It is still an execution the registry is tracking,
		// so it is running by the registry's own definition -- but the raw word is what says the two
		// sides disagree, and hiding it would make a vocabulary change look like a stuck node.
		FUnrealCanvasExecutionSummary Summary;
		Summary.Status = TEXT("throttled");

		const FUnrealCanvasNodeRunState State = Summary.ToRunState(0.0);
		TestTrue(TEXT("an unknown status is treated as running"), State.IsRunning());
		TestEqual(TEXT("...and reported in the registry's own words"), State.StatusText(), FString(TEXT("throttled")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRunCoordinatorWriteVersionTest, "UnrealCanvas.RunCoordinator.WriteVersion", UnrealCanvasTest::Flags)

bool FUnrealCanvasRunCoordinatorWriteVersionTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasRunCoordinatorTest;

	FUnrealCanvasBoardDoc Doc(MakeShared<FMemoryContainer>(FString(CanvasWithStaleError), TEXT("cnv-run")));
	FText LoadError;
	if (!TestTrue(TEXT("the fixture canvas loads"), Doc.Load(LoadError)))
	{
		AddError(LoadError.ToString());
		return false;
	}

	const TSharedPtr<FJsonObject> Result = ParseObject(*this, ResultDocument);

	FText WriteError;
	if (!TestTrue(TEXT("the result is recorded on the node"),
		FUnrealCanvasRunCoordinator::AppendResultVersion(Doc, TEXT("img-1"), Result, WriteError)))
	{
		AddError(WriteError.ToString());
		return false;
	}

	TestTrue(TEXT("the document is dirty, so a save is owed"), Doc.IsDirty());

	const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(TEXT("img-1"));
	if (!Node.IsValid())
	{
		AddError(TEXT("the fixture node vanished"));
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Versions = nullptr;
	if (!TestTrue(TEXT("the node has a versions array"), Node->TryGetArrayField(TEXT("versions"), Versions)) || !Versions)
	{
		return false;
	}

	// Appended, never replacing. A node that had one version now has two -- losing the old one would
	// silently empty a version strip the user has been picking from.
	if (!TestEqual(TEXT("the new version is appended to the existing history"), Versions->Num(), 2))
	{
		return false;
	}

	double ActiveIndex = -1.0;
	Node->TryGetNumberField(TEXT("activeVersionIndex"), ActiveIndex);
	TestEqual(TEXT("...and becomes the active one"), static_cast<int32>(ActiveIndex), 1);

	const TSharedPtr<FJsonObject>* Written = nullptr;
	if (!TestTrue(TEXT("the appended entry is an object"), (*Versions)[1]->TryGetObject(Written)) || !Written)
	{
		return false;
	}

	FString Type;
	(*Written)->TryGetStringField(TEXT("type"), Type);
	TestEqual(TEXT("a version is the result document plus a type"), Type, FString(TEXT("result")));

	FString VersionId;
	(*Written)->TryGetStringField(TEXT("id"), VersionId);
	TestEqual(TEXT("the version id is the result's, which is what the index directory is named for"),
		VersionId, FString(TEXT("res-42")));

	const TArray<FString> Files = [&]
	{
		TArray<FString> Out;
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if ((*Written)->TryGetArrayField(TEXT("files"), Array) && Array)
		{
			for (const TSharedPtr<FJsonValue>& Value : *Array)
			{
				Out.Add(Value->AsString());
			}
		}
		return Out;
	}();
	TestEqual(TEXT("the files come across"), Files.Num(), 1);

	FString Thumbnail;
	(*Written)->TryGetStringField(TEXT("thumbnail"), Thumbnail);
	TestFalse(TEXT("so does the strip thumbnail"), Thumbnail.IsEmpty());

	FString BodyPreview;
	(*Written)->TryGetStringField(TEXT("bodyPreview"), BodyPreview);
	TestFalse(TEXT("and the body preview, which is what paints the node before any file is read"),
		BodyPreview.IsEmpty());

	// The whole point of copying the result object rather than picking fields out of it. These three
	// keys are read by the other client, and the server keeps adding to the map -- a field-by-field
	// copy would drop whatever it learns to write next, and nothing would fail until someone looked
	// for it.
	const TSharedPtr<FJsonObject>* Metadata = nullptr;
	if (TestTrue(TEXT("metadata survives"), (*Written)->TryGetObjectField(TEXT("metadata"), Metadata)) && Metadata)
	{
		TestTrue(TEXT("...including _outputValues, which is keyed by pin NAME"),
			(*Metadata)->HasField(TEXT("_outputValues")));
		TestTrue(TEXT("...including _contentHashes, which is keyed by pin ID"),
			(*Metadata)->HasField(TEXT("_contentHashes")));
		TestTrue(TEXT("...including _executionParams, which is what makes the version reproducible"),
			(*Metadata)->HasField(TEXT("_executionParams")));
		TestTrue(TEXT("...and the execution id it came from"), (*Metadata)->HasField(TEXT("executionId")));
	}

	// `results[]` is left exactly as the document had it. A canvas is SAVED with `results: []` and
	// repopulated on load from the on-disk index -- all 2897 nodes of the 332-canvas corpus carry an
	// empty one -- so writing here would put bytes in the document that the web strips on its next
	// save, and the round trip would report a diff on every run.
	const TArray<TSharedPtr<FJsonValue>>* Results = nullptr;
	if (TestTrue(TEXT("results[] is still there"), Node->TryGetArrayField(TEXT("results"), Results)) && Results)
	{
		TestEqual(TEXT("...and still empty, because that is what a saved canvas holds"), Results->Num(), 0);
	}

	// The stale failure is gone. Without this the node keeps its red chip under a result it just
	// produced successfully, because the live state is cleared on completion and the document is what
	// every reader falls back to.
	FString Status;
	Node->TryGetStringField(TEXT("status"), Status);
	TestEqual(TEXT("a successful run clears the node's recorded failure"), Status, FString(TEXT("idle")));
	TestFalse(TEXT("...and its message"), Node->HasField(TEXT("errorMessage")));
	TestFalse(TEXT("...and the progress a previous run stranded"), Node->HasField(TEXT("progress")));
	TestFalse(TEXT("...and the phase it stranded with it"), Node->HasField(TEXT("statusMessage")));

	// A node that has never produced anything: the array has to be created, not appended to.
	{
		FText FreshError;
		TestTrue(TEXT("a node with no history gets its first version"),
			FUnrealCanvasRunCoordinator::AppendResultVersion(Doc, TEXT("fresh-1"), Result, FreshError));

		const TSharedPtr<FJsonObject> Fresh = Doc.FindNodeById(TEXT("fresh-1"));
		const TArray<TSharedPtr<FJsonValue>>* FreshVersions = nullptr;
		if (Fresh.IsValid() && Fresh->TryGetArrayField(TEXT("versions"), FreshVersions) && FreshVersions)
		{
			TestEqual(TEXT("...one of them"), FreshVersions->Num(), 1);
			double FreshIndex = -1.0;
			Fresh->TryGetNumberField(TEXT("activeVersionIndex"), FreshIndex);
			TestEqual(TEXT("...and it is active"), static_cast<int32>(FreshIndex), 0);
		}
		else
		{
			AddError(TEXT("the fresh node did not get a versions array"));
		}
	}

	// Refusals, both of which are reachable in production: a node deleted while its generation ran,
	// and a persist that answered 2xx with nothing in it.
	{
		FText MissingError;
		TestFalse(TEXT("a node that is no longer on the canvas is refused"),
			FUnrealCanvasRunCoordinator::AppendResultVersion(Doc, TEXT("does-not-exist"), Result, MissingError));
		TestTrue(TEXT("...naming the node, so the log says which generation was lost"),
			MissingError.ToString().Contains(TEXT("does-not-exist")));

		FText NullError;
		TestFalse(TEXT("a null result document is refused"),
			FUnrealCanvasRunCoordinator::AppendResultVersion(Doc, TEXT("img-1"), nullptr, NullError));
		TestFalse(TEXT("...with a reason"), NullError.IsEmpty());
	}

	// The write-back must survive the round trip it just dirtied -- an appended version that cannot
	// be serialised back is a result the next open cannot see.
	{
		FText SaveError;
		if (TestTrue(TEXT("the edited document saves"), UnrealCanvasTest::SaveNow(Doc, SaveError)))
		{
			FUnrealCanvasBoardDoc Reloaded(MakeShared<FMemoryContainer>(
				static_cast<FMemoryContainer&>(Doc.GetContainer()).Json, TEXT("cnv-run")));
			FText ReloadError;
			if (TestTrue(TEXT("and reloads"), Reloaded.Load(ReloadError)))
			{
				const TSharedPtr<FJsonObject> ReloadedNode = Reloaded.FindNodeById(TEXT("img-1"));
				const TArray<TSharedPtr<FJsonValue>>* ReloadedVersions = nullptr;
				if (ReloadedNode.IsValid() && ReloadedNode->TryGetArrayField(TEXT("versions"), ReloadedVersions) && ReloadedVersions)
				{
					TestEqual(TEXT("with both versions still on the node"), ReloadedVersions->Num(), 2);
				}
				else
				{
					AddError(TEXT("the reloaded node lost its versions"));
				}
			}
			else
			{
				AddError(ReloadError.ToString());
			}
		}
		else
		{
			AddError(SaveError.ToString());
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
