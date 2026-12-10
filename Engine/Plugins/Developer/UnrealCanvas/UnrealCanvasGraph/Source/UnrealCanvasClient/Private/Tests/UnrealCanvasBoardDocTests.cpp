// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBoardDoc.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "UnrealCanvasBoardContainer.h"
#include "UnrealCanvasBoardFileContainer.h"
#include "UnrealCanvasTestFlags.h"
#include "UnrealCanvasTestSave.h"
#include "Tests/UnrealCanvasTestContainer.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * The round-trip goldens.
 *
 * This editor's whole coexistence story is one claim: a canvas opened here and saved again is still
 * the canvas the web UI wrote, including every field this editor has never heard of. That claim is
 * cheap to make and easy to break -- a struct mirror, a "tidy up the document on load", a dropped
 * null -- and it breaks silently: the file still parses, the web UI still opens it, and the user
 * discovers weeks later that their annotations are gone. So it is asserted, on a fixture built out of
 * the shapes that break serialisers, and then again on the real corpus on any machine that has one.
 */
namespace UnrealCanvasBoardDocTest
{
	/**
	 * A container over an in-memory string.
	 *
	 * Test-local on purpose: it exists so a round-trip assertion never touches a disk, which keeps the
	 * test hermetic and makes what it proves unambiguous -- any difference is the document model's,
	 * not the filesystem's.
	 */
	// The in-memory document backend, shared by every headless suite in this module. Was a copy here,
	// and in four other test files; see UnrealCanvasTestContainer.h on why five of them accumulated.
	using UnrealCanvasTest::FMemoryContainer;

	/**
	 * Deep semantic comparison, collecting the JSON-pointer path of every difference.
	 *
	 * The engine's FJsonValue::CompareEqual is not used for two reasons. It answers only "equal?",
	 * which on a forty-node production canvas is an unactionable result -- the path is the entire
	 * value of the assertion. And it deliberately treats a number, a bool and a string as equal when
	 * their simple-variant forms match, which is exactly the drift this test exists to catch: the web
	 * UI is TypeScript, so a param that arrives as "1" and leaves as 1 changes what `typeof` says and
	 * therefore what the frontend does with it.
	 */
	void Diff(const TSharedPtr<FJsonValue>& Lhs, const TSharedPtr<FJsonValue>& Rhs, const FString& Path, TArray<FString>& OutDiffs)
	{
		// Cap the report rather than the walk: a systemic difference (say, every float reformatted)
		// otherwise produces thousands of lines and buries the one that matters.
		if (OutDiffs.Num() >= 40)
		{
			return;
		}

		const bool bLhsValid = Lhs.IsValid();
		const bool bRhsValid = Rhs.IsValid();
		if (!bLhsValid || !bRhsValid)
		{
			if (bLhsValid != bRhsValid)
			{
				OutDiffs.Add(FString::Printf(TEXT("%s: %s"), *Path, bLhsValid ? TEXT("dropped") : TEXT("added")));
			}
			return;
		}

		if (Lhs->Type != Rhs->Type)
		{
			OutDiffs.Add(FString::Printf(TEXT("%s: type %d -> %d"), *Path, static_cast<int32>(Lhs->Type), static_cast<int32>(Rhs->Type)));
			return;
		}

		switch (Lhs->Type)
		{
		case EJson::None:
		case EJson::Null:
			return;

		case EJson::Boolean:
			if (Lhs->AsBool() != Rhs->AsBool())
			{
				OutDiffs.Add(FString::Printf(TEXT("%s: %s -> %s"), *Path,
					Lhs->AsBool() ? TEXT("true") : TEXT("false"), Rhs->AsBool() ? TEXT("true") : TEXT("false")));
			}
			return;

		case EJson::Number:
			// Exact double equality is the right test, not a tolerance. JSON numbers survive a
			// parse/print cycle bit-for-bit or they do not; a tolerance here would hide the one bug
			// worth finding, a writer that loses precision.
			if (Lhs->AsNumber() != Rhs->AsNumber())
			{
				OutDiffs.Add(FString::Printf(TEXT("%s: %.17g -> %.17g"), *Path, Lhs->AsNumber(), Rhs->AsNumber()));
			}
			return;

		case EJson::String:
			if (Lhs->AsString() != Rhs->AsString())
			{
				OutDiffs.Add(FString::Printf(TEXT("%s: \"%s\" -> \"%s\""), *Path, *Lhs->AsString(), *Rhs->AsString()));
			}
			return;

		case EJson::Array:
		{
			const TArray<TSharedPtr<FJsonValue>>& LhsArray = Lhs->AsArray();
			const TArray<TSharedPtr<FJsonValue>>& RhsArray = Rhs->AsArray();
			if (LhsArray.Num() != RhsArray.Num())
			{
				OutDiffs.Add(FString::Printf(TEXT("%s: length %d -> %d"), *Path, LhsArray.Num(), RhsArray.Num()));
				return;
			}
			for (int32 Index = 0; Index < LhsArray.Num(); ++Index)
			{
				Diff(LhsArray[Index], RhsArray[Index], FString::Printf(TEXT("%s/%d"), *Path, Index), OutDiffs);
			}
			return;
		}

		case EJson::Object:
		{
			const TSharedPtr<FJsonObject> LhsObject = Lhs->AsObject();
			const TSharedPtr<FJsonObject> RhsObject = Rhs->AsObject();
			if (!LhsObject.IsValid() || !RhsObject.IsValid())
			{
				if (LhsObject.IsValid() != RhsObject.IsValid())
				{
					OutDiffs.Add(FString::Printf(TEXT("%s: object validity changed"), *Path));
				}
				return;
			}

			// `auto` rather than a spelled-out TPair: FJsonObject's key type is an engine detail that
			// has already changed once (FString -> UE::FSharedString), and this test has no reason to
			// break on the next change. `*Key` yields the TCHAR* either way.
			for (const auto& Pair : LhsObject->Values)
			{
				const TSharedPtr<FJsonValue>* Other = RhsObject->Values.Find(Pair.Key);
				Diff(Pair.Value, Other ? *Other : TSharedPtr<FJsonValue>(),
					FString::Printf(TEXT("%s/%s"), *Path, *Pair.Key), OutDiffs);
			}
			// Keys only on the right are additions -- a save that invents fields is as much a
			// coexistence break as one that drops them, because the web UI will read them.
			for (const auto& Pair : RhsObject->Values)
			{
				if (!LhsObject->Values.Contains(Pair.Key))
				{
					OutDiffs.Add(FString::Printf(TEXT("%s/%s: added"), *Path, *Pair.Key));
				}
			}
			return;
		}

		default:
			return;
		}
	}

	/** Parses, returning null on failure so callers can report the source rather than the parser. */
	TSharedPtr<FJsonObject> Parse(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		return (FJsonSerializer::Deserialize(Reader, Object) && Object.IsValid()) ? Object : nullptr;
	}

	/** Compares two documents, reporting differences into the test. True when identical. */
	bool ExpectSemanticallyEqual(FAutomationTestBase& Test, const FString& Label, const FString& Before, const FString& After)
	{
		const TSharedPtr<FJsonObject> BeforeObject = Parse(Before);
		const TSharedPtr<FJsonObject> AfterObject = Parse(After);
		if (!BeforeObject.IsValid() || !AfterObject.IsValid())
		{
			Test.AddError(FString::Printf(TEXT("%s: %s did not parse"), *Label,
				BeforeObject.IsValid() ? TEXT("the saved document") : TEXT("the source document")));
			return false;
		}

		TArray<FString> Diffs;
		Diff(MakeShared<FJsonValueObject>(BeforeObject), MakeShared<FJsonValueObject>(AfterObject), FString(), Diffs);
		for (const FString& Line : Diffs)
		{
			Test.AddError(FString::Printf(TEXT("%s: %s"), *Label, *Line));
		}
		return Diffs.IsEmpty();
	}

	/**
	 * A canvas cut down to the shapes that break round-trips, not a realistic canvas.
	 *
	 * Every entry is here because some serialiser somewhere gets it wrong: nulls get dropped, empty
	 * containers get omitted, `1` comes back as `1.0` and stops being an integer to TypeScript,
	 * numeric strings get helpfully converted, non-ASCII gets mangled or double-escaped, deep nesting
	 * gets flattened. `annotations`, `collab` and `notARealField` stand in for the fields this editor
	 * does not model -- they are the actual subject of the test.
	 */
	const TCHAR* const FixtureCanvas = TEXT(R"JSON(
{
  "id": "fixture-canvas",
  "version": 3,
  "name": "Round-trip fixture",
  "nodes": [
    {
      "id": "n1",
      "kind": "textInput",
      "position": { "x": -1280.5, "y": 0 },
      "params": { "text": "hello é世界 \"quoted\" \\ backslash\nnewline\ttab" },
      "unmodelledNodeField": { "keptVerbatim": true }
    },
    {
      "id": "n2",
      "kind": "imageGenerator",
      "position": { "x": 0.10000000000000001, "y": 1e-7 },
      "width": 240,
      "height": 288,
      "params": {
        "modelId": "gemini-3-1-flash-image",
        "numOutputs": 1,
        "seed": 9007199254740993,
        "guidance": 7.5,
        "stringThatLooksNumeric": "1",
        "explicitNull": null,
        "emptyObject": {},
        "emptyArray": [],
        "nestedArrays": [[1, 2], [3, [4, [5]]]],
        "falseFlag": false
      },
      "versions": [
        { "id": "v1", "createdAt": 1755993600000, "files": ["blob/ab/cd/abcdef"] }
      ]
    }
  ],
  "edges": [
    { "id": "e1", "source": "n1", "sourceHandle": "text", "target": "n2", "targetHandle": "prompt" }
  ],
  "annotations": [ { "id": "a1", "kind": "mask", "points": [0, 0, 1, 1] } ],
  "collab": { "room": "abc", "awareness": null },
  "notARealField": "survives"
}
)JSON");

	/**
	 * A canvas UE's JSON DOM cannot hold: `Normal` and `normal` are siblings.
	 *
	 * Not a contrived shape. Unreal Canvas's unrealRender node writes both spellings into a version's
	 * `_outputValues`, and 51 of the 283 canvases in the reference corpus contain it. FString's
	 * equality and hash are case-insensitive, so the DOM keeps one and the other is gone before any
	 * code above the reader can see it.
	 */
	const TCHAR* const CollidingCanvas = TEXT(R"JSON(
{
  "id": "colliding-canvas",
  "nodes": [
    {
      "id": "n1",
      "kind": "unrealRender",
      "versions": [
        {
          "id": "v1",
          "metadata": {
            "_outputValues": {
              "beauty": "blobs/aa/beauty.png",
              "Normal": "blobs/bb/normal.png",
              "normal": "blobs/bb/normal.png",
              "Depth": "blobs/cc/depth.png",
              "depth": "blobs/cc/depth.png"
            }
          }
        }
      ]
    }
  ]
}
)JSON");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBoardDocRoundTripTest, "UnrealCanvas.CanvasDoc.RoundTrip", UnrealCanvasTest::Flags)

bool FUnrealCanvasBoardDocRoundTripTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBoardDocTest;

	const TSharedRef<FMemoryContainer> Container = MakeShared<FMemoryContainer>(FString(FixtureCanvas));
	FUnrealCanvasBoardDoc Doc(Container);

	FText Error;
	if (!TestTrue(TEXT("fixture loads"), Doc.Load(Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestFalse(TEXT("a freshly loaded document is not dirty"), Doc.IsDirty());

	const FString Before = Container->Json;
	if (!TestTrue(TEXT("untouched save succeeds"), UnrealCanvasTest::SaveNow(Doc, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestEqual(TEXT("save wrote exactly once"), Container->WriteCount, 1);

	ExpectSemanticallyEqual(*this, TEXT("untouched round-trip"), Before, Container->Json);

	// The contract is semantic equality, NOT byte equality, and that is a deliberate limit rather than
	// an oversight. The web UI writes with JSON.stringify(doc, null, 2): two-space indents, LF, and
	// `"key": {` on one line. UE's writer puts an object value on its own line (JsonWriter.h,
	// WriteObjectStart(Identifier)) and writes tabs and LINE_TERMINATOR, and only the tabs and the
	// terminator are print-policy hooks -- the brace placement is the writer's own structure. So a
	// first save reformats the whole document: measured across the real corpus at 0/283 byte-identical
	// and 6.1% smaller, semantically identical throughout. Closing that gap would mean changing a
	// shared engine writer for every UE JSON consumer, which buys nothing the semantic differ above
	// does not already give us. Recorded, not chased.
	//
	// What must hold is that the reformat is a FIXPOINT. Without this, a writer that normalises on the
	// first pass but not identically on the second would pass the assertion above while making every
	// save churn the file -- and a canvas whose bytes change on every open is one nobody can diff.
	FUnrealCanvasBoardDoc Reopened(Container);
	if (TestTrue(TEXT("the saved document reloads"), Reopened.Load(Error)))
	{
		const FString OnceSaved = Container->Json;
		TestTrue(TEXT("second save succeeds"), UnrealCanvasTest::SaveNow(Reopened, Error));
		TestEqual(TEXT("save is a byte-level fixpoint"), Container->Json, OnceSaved);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBoardDocEditPreservesTest, "UnrealCanvas.CanvasDoc.EditPreservesUnmodelledFields", UnrealCanvasTest::Flags)

bool FUnrealCanvasBoardDocEditPreservesTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBoardDocTest;

	// An untouched round-trip is the weaker half of the contract; the real claim is that an edit
	// changes the one field it names and nothing else. Every mutation is held to this; it is checked
	// here against the simplest one: a node moved.
	const TSharedRef<FMemoryContainer> Container = MakeShared<FMemoryContainer>(FString(FixtureCanvas));
	FUnrealCanvasBoardDoc Doc(Container);

	FText Error;
	if (!TestTrue(TEXT("fixture loads"), Doc.Load(Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	const FString Before = Container->Json;

	const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
	if (!Doc.GetRootMutable()->TryGetArrayField(TEXT("nodes"), Nodes) || Nodes->Num() < 1)
	{
		AddError(TEXT("fixture has no nodes array"));
		return false;
	}

	const TSharedPtr<FJsonObject> Position = (*Nodes)[0]->AsObject()->GetObjectField(TEXT("position"));
	Position->SetNumberField(TEXT("x"), 42.0);
	Doc.MarkDirty();

	TestTrue(TEXT("dirty after an edit"), Doc.IsDirty());
	if (!TestTrue(TEXT("save succeeds"), UnrealCanvasTest::SaveNow(Doc, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestFalse(TEXT("a successful save clears dirty"), Doc.IsDirty());

	const TSharedPtr<FJsonObject> BeforeObject = Parse(Before);
	const TSharedPtr<FJsonObject> AfterObject = Parse(Container->Json);
	if (!BeforeObject.IsValid() || !AfterObject.IsValid())
	{
		AddError(TEXT("a document did not parse"));
		return false;
	}

	TArray<FString> Diffs;
	Diff(MakeShared<FJsonValueObject>(BeforeObject), MakeShared<FJsonValueObject>(AfterObject), FString(), Diffs);

	// Exactly one difference, and it is the one asked for. Asserting the count is what makes this a
	// preservation test rather than an "it saved" test.
	if (TestEqual(TEXT("an edit changes exactly one value"), Diffs.Num(), 1))
	{
		TestTrue(FString::Printf(TEXT("the changed value is the moved node's x (got '%s')"), *Diffs[0]),
			Diffs[0].StartsWith(TEXT("/nodes/0/position/x:")));
	}
	else
	{
		for (const FString& Line : Diffs)
		{
			AddError(FString::Printf(TEXT("unexpected change: %s"), *Line));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBoardDocLossyLoadTest, "UnrealCanvas.CanvasDoc.RefusesLossySave", UnrealCanvasTest::Flags)

bool FUnrealCanvasBoardDocLossyLoadTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBoardDocTest;

	// This is the one failure the round-trip tests are blind to by construction. They compare a parsed
	// document against a parsed document, so anything the READER loses is missing from both sides and
	// they agree perfectly on a document that has just been damaged. It took a JavaScript reader --
	// the actual consumer -- to see it, and this test is what keeps it seen from here.
	const TSharedRef<FMemoryContainer> Container = MakeShared<FMemoryContainer>(FString(CollidingCanvas));
	FUnrealCanvasBoardDoc Doc(Container);

	FText Error;
	if (!TestTrue(TEXT("a colliding canvas still opens"), Doc.Load(Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	// Proof the damage is real rather than theoretical, and proof of exactly how much: five fields
	// were written, four survive.
	const TSharedPtr<FJsonObject>* Outputs = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
	if (Doc.GetRoot()->TryGetArrayField(TEXT("nodes"), Nodes) && Nodes->Num() == 1)
	{
		const TSharedPtr<FJsonObject>& Node = (*Nodes)[0]->AsObject();
		const TArray<TSharedPtr<FJsonValue>>* Versions = nullptr;
		if (Node->TryGetArrayField(TEXT("versions"), Versions) && Versions->Num() == 1)
		{
			const TSharedPtr<FJsonObject>* Metadata = nullptr;
			if ((*Versions)[0]->AsObject()->TryGetObjectField(TEXT("metadata"), Metadata))
			{
				(*Metadata)->TryGetObjectField(TEXT("_outputValues"), Outputs);
			}
		}
	}

	if (TestNotNull(TEXT("the outputs object is where the fixture puts it"), Outputs) && Outputs != nullptr)
	{
		TestEqual(TEXT("two of the five fields were lost to the reader"), (*Outputs)->Values.Num(), 3);
	}

	TestFalse(TEXT("a lossy document cannot be saved"), Doc.CanSave());
	TestFalse(TEXT("the reason is stated"), Doc.GetLossyLoadReason().IsEmpty());

	// The reason has to name the fields. "This canvas is read-only" with no path is a dead end for
	// whoever has to decide whether it matters.
	const FString Reason = Doc.GetLossyLoadReason().ToString();
	TestTrue(TEXT("the reason names the colliding field"), Reason.Contains(TEXT("Normal")));
	TestTrue(TEXT("the reason gives its path"), Reason.Contains(TEXT("/nodes/0/versions/0/metadata/_outputValues")));

	// And the refusal must be enforced at the write, not merely advertised by a getter.
	FText SaveError;
	TestFalse(TEXT("Save refuses"), UnrealCanvasTest::SaveNow(Doc, SaveError));
	TestFalse(TEXT("the refusal explains itself"), SaveError.IsEmpty());
	TestEqual(TEXT("nothing was written"), Container->WriteCount, 0);

	// The scanner reports every collision, not just the first: a document is only safe to save once
	// all of them are gone, so a caller counting on "fix the reported one and retry" needs them all.
	TArray<FString> Paths;
	FUnrealCanvasBoardDoc::FindUnrepresentableFields(FString(CollidingCanvas), Paths);
	TestEqual(TEXT("both collisions are reported"), Paths.Num(), 2);

	// An exact duplicate key is legal JSON and equally unrepresentable -- last one wins in every
	// parser, including the web UI's, so this is a warning about the source, not about the reader.
	TArray<FString> Duplicates;
	FUnrealCanvasBoardDoc::FindUnrepresentableFields(TEXT(R"({"a": 1, "b": {"c": 2, "c": 3}})"), Duplicates);
	if (TestEqual(TEXT("a duplicated key is reported"), Duplicates.Num(), 1))
	{
		TestTrue(TEXT("and named as a duplicate rather than a collision"), Duplicates[0].Contains(TEXT("/b/c: duplicated")));
	}

	// The clean fixture must NOT trip the scanner, or the read-only gate would fire on every canvas
	// and this whole mechanism would be a nuisance instead of a safeguard.
	TArray<FString> None;
	FUnrealCanvasBoardDoc::FindUnrepresentableFields(FString(FixtureCanvas), None);
	TestEqual(TEXT("a clean canvas reports nothing"), None.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBoardFileContainerTest, "UnrealCanvas.CanvasDoc.FileContainerAtomicWrite", UnrealCanvasTest::Flags)

bool FUnrealCanvasBoardFileContainerTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBoardDocTest;

	// Everything above this uses an in-memory container, which is what makes those tests hermetic --
	// and also means the code that actually touches the user's canvases was untested. The atomic
	// temp+rename write is not an incidental detail: a power cut once zeroed every open canvas JSON,
	// and that is the reason WriteDocument is shaped the way it is.
	const FString Dir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealCanvasTests"));
	const FString Path = FPaths::Combine(Dir, TEXT("file-container.json"));
	IFileManager::Get().Delete(*Path, /*bRequireExists*/ false, /*bEvenReadOnly*/ true, /*bQuiet*/ true);

	const TSharedRef<FUnrealCanvasBoardFileContainer> Container = MakeShared<FUnrealCanvasBoardFileContainer>(TEXT("file-container"), Path);
	TestFalse(TEXT("a canvas that was never written does not exist"), Container->Exists());

	FText Error;
	if (!TestTrue(TEXT("first write succeeds"), UnrealCanvasTest::WriteNow(*Container, FString(FixtureCanvas), Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestTrue(TEXT("the canvas now exists"), Container->Exists());

	FString ReadBack;
	if (TestTrue(TEXT("read-back succeeds"), Container->ReadDocument(ReadBack, Error)))
	{
		// UTF-8 without BOM, and the non-ASCII in the fixture proves it: a BOM or a bad encoding makes
		// the file byte-different for no reason and, worse, can make it unparseable to the web UI.
		TestEqual(TEXT("bytes survive the file round-trip"), ReadBack, FString(FixtureCanvas));
		TestFalse(TEXT("no BOM was written"), ReadBack.StartsWith(TEXT("﻿")));
	}

	// Overwriting is the normal case -- a canvas is saved many times -- so the rename-over-existing
	// path is the one that matters, not the create path.
	const FString Second = TEXT("{\"id\":\"file-container\",\"nodes\":[]}");
	if (TestTrue(TEXT("overwrite succeeds"), UnrealCanvasTest::WriteNow(*Container, Second, Error)))
	{
		FString AfterOverwrite;
		Container->ReadDocument(AfterOverwrite, Error);
		TestEqual(TEXT("overwrite replaced the whole document"), AfterOverwrite, Second);
	}

	// A leftover .tmp means the rename did not happen and the "atomic" write is really a write plus a
	// copy -- which is exactly the state that power cut left canvases in.
	TArray<FString> Leftovers;
	IFileManager::Get().FindFiles(Leftovers, *FPaths::Combine(Dir, TEXT("*.tmp")), /*Files*/ true, /*Directories*/ false);
	TestEqual(TEXT("no temporary files are left behind"), Leftovers.Num(), 0);

	// A real canvas, round-tripped onto disk and left where a non-UE consumer can be pointed at it.
	// The web UI is the actual consumer of these bytes and it is a JavaScript runtime, not this one:
	// the reformat recorded in the RoundTrip test is only safe if THAT runtime reads the result the
	// same way. This test cannot assert that -- it has no JS engine -- so it produces the artifact and
	// says where, and the assertion is made outside. Writing to Saved/ rather than back into the
	// storage root is the point: nothing here may touch the user's live canvases.
	const FString StorageRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_STORAGE_ROOT"));
	if (StorageRoot.IsEmpty())
	{
		AddInfo(TEXT("UNREALCANVAS_STORAGE_ROOT is unset, so no real canvas was round-tripped for external checking."));
		return true;
	}

	const FString CanvasDir = FPaths::Combine(StorageRoot, TEXT("canvases"));
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(CanvasDir, TEXT("*.json")), /*Files*/ true, /*Directories*/ false);
	if (Files.IsEmpty())
	{
		AddInfo(FString::Printf(TEXT("No canvases under %s, so nothing was round-tripped for external checking."), *CanvasDir));
		return true;
	}

	// Biggest, not first: the widest variety of node kinds, params and unmodelled fields is where an
	// encoding or precision problem is most likely to be sitting.
	Files.Sort([&CanvasDir](const FString& A, const FString& B)
	{
		return IFileManager::Get().FileSize(*FPaths::Combine(CanvasDir, A))
			> IFileManager::Get().FileSize(*FPaths::Combine(CanvasDir, B));
	});

	// Biggest that this editor will actually save. A canvas with capitalisation-colliding fields is
	// deliberately refused (see UnrealCanvas.CanvasDoc.RefusesLossySave), and handing one to the external
	// checker would produce a confusing failure about a file we never claimed to be able to write.
	FString SourceJson;
	FString SourceFile;
	for (const FString& Candidate : Files)
	{
		FString Json;
		TArray<FString> Collisions;
		if (FFileHelper::LoadFileToString(Json, *FPaths::Combine(CanvasDir, Candidate)))
		{
			FUnrealCanvasBoardDoc::FindUnrepresentableFields(Json, Collisions);
			if (Collisions.IsEmpty())
			{
				SourceJson = MoveTemp(Json);
				SourceFile = Candidate;
				break;
			}
		}
	}

	if (SourceFile.IsEmpty())
	{
		AddWarning(TEXT("No savable canvas in the corpus, so nothing was round-tripped for external checking."));
		return true;
	}

	const FString OutPath = FPaths::Combine(Dir, TEXT("roundtripped-real-canvas.json"));
	const TSharedRef<FUnrealCanvasBoardFileContainer> Real = MakeShared<FUnrealCanvasBoardFileContainer>(TEXT("real"), OutPath);

	// Seed the copy with the web UI's own bytes, then load and save it through the normal path, so
	// what lands is exactly what a Slate save produces -- not a specially-built artifact.
	if (TestTrue(TEXT("real canvas copied out of the storage root"), UnrealCanvasTest::WriteNow(*Real, SourceJson, Error)))
	{
		FUnrealCanvasBoardDoc Doc(Real);
		if (TestTrue(TEXT("real canvas loads"), Doc.Load(Error)) && TestTrue(TEXT("real canvas saves"), UnrealCanvasTest::SaveNow(Doc, Error)))
		{
			AddInfo(FString::Printf(TEXT("Round-tripped '%s' (%.2f MB) to %s -- check it with scripts/slate-drive/json-roundtrip-check.mjs."),
				*SourceFile, SourceJson.Len() / (1024.f * 1024.f), *FPaths::ConvertRelativePathToFull(OutPath)));
		}
		else
		{
			AddError(Error.ToString());
		}
	}
	else
	{
		AddError(Error.ToString());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBoardDocDifferTest, "UnrealCanvas.CanvasDoc.DifferDetectsDrift", UnrealCanvasTest::Flags)

bool FUnrealCanvasBoardDocDifferTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBoardDocTest;

	// The round-trip tests above are only as good as the differ, and a differ that returns "no
	// differences" for everything passes all of them. So the differ is itself negative-tested: each
	// case is a corruption the document model could plausibly introduce, paired with the path the
	// differ has to name. Without this the whole file is a test that cannot fail.
	struct FCase
	{
		const TCHAR* What;
		const TCHAR* Lhs;
		const TCHAR* Rhs;
		int32 ExpectedCount;
		const TCHAR* ExpectedFirstPath;
	};

	const FCase Cases[] = {
		{ TEXT("identical"),          TEXT(R"({"a":1,"b":[1,2]})"), TEXT(R"({"a":1,"b":[1,2]})"), 0, nullptr },
		{ TEXT("dropped field"),      TEXT(R"({"a":1,"keep":2})"),  TEXT(R"({"a":1})"),           1, TEXT("/keep") },
		{ TEXT("invented field"),     TEXT(R"({"a":1})"),           TEXT(R"({"a":1,"new":2})"),   1, TEXT("/new") },
		// The one FJsonValue::CompareEqual would call equal. TypeScript reads these differently, so
		// this case is the reason the differ exists at all rather than delegating to the engine.
		{ TEXT("number became string"), TEXT(R"({"n":1})"),          TEXT(R"({"n":"1"})"),         1, TEXT("/n") },
		{ TEXT("bool became number"),  TEXT(R"({"b":true})"),        TEXT(R"({"b":1})"),           1, TEXT("/b") },
		{ TEXT("precision lost"),     TEXT(R"({"f":0.1})"),         TEXT(R"({"f":0.100000001})"), 1, TEXT("/f") },
		{ TEXT("null became value"),  TEXT(R"({"n":null})"),        TEXT(R"({"n":0})"),           1, TEXT("/n") },
		{ TEXT("array shortened"),    TEXT(R"({"a":[1,2,3]})"),     TEXT(R"({"a":[1,2]})"),       1, TEXT("/a") },
		{ TEXT("array reordered"),    TEXT(R"({"a":[1,2]})"),       TEXT(R"({"a":[2,1]})"),       2, TEXT("/a/0") },
		{ TEXT("nested path named"),  TEXT(R"({"nodes":[{"params":{"seed":7}}]})"),
		                              TEXT(R"({"nodes":[{"params":{"seed":8}}]})"), 1, TEXT("/nodes/0/params/seed") },
		{ TEXT("object became array"), TEXT(R"({"v":{}})"),         TEXT(R"({"v":[]})"),          1, TEXT("/v") },
	};

	for (const FCase& Case : Cases)
	{
		const TSharedPtr<FJsonObject> Lhs = Parse(Case.Lhs);
		const TSharedPtr<FJsonObject> Rhs = Parse(Case.Rhs);
		if (!Lhs.IsValid() || !Rhs.IsValid())
		{
			AddError(FString::Printf(TEXT("%s: case JSON did not parse"), Case.What));
			continue;
		}

		TArray<FString> Diffs;
		Diff(MakeShared<FJsonValueObject>(Lhs), MakeShared<FJsonValueObject>(Rhs), FString(), Diffs);

		if (!TestEqual(FString::Printf(TEXT("%s: difference count"), Case.What), Diffs.Num(), Case.ExpectedCount))
		{
			for (const FString& Line : Diffs)
			{
				AddInfo(FString::Printf(TEXT("  %s reported: %s"), Case.What, *Line));
			}
			continue;
		}

		if (Case.ExpectedFirstPath && Diffs.Num() > 0)
		{
			TestTrue(FString::Printf(TEXT("%s: names path %s (got '%s')"), Case.What, Case.ExpectedFirstPath, *Diffs[0]),
				Diffs[0].StartsWith(FString(Case.ExpectedFirstPath) + TEXT(":")));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBoardDocRealCorpusTest, "UnrealCanvas.CanvasDoc.RealCorpus", UnrealCanvasTest::Flags)

bool FUnrealCanvasBoardDocRealCorpusTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBoardDocTest;

	// A fixture proves the shapes someone thought of. The corpus proves the shapes the product
	// actually produces -- two years of schema drift, half-migrated documents, fields written by
	// features that no longer exist. It is opt-in because a storage root is machine-specific, and it
	// reports the skip rather than passing silently, so a green run on CI is never mistaken for
	// corpus coverage.
	FString StorageRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_STORAGE_ROOT"));
	if (StorageRoot.IsEmpty())
	{
		AddInfo(TEXT("SKIP: set UNREALCANVAS_STORAGE_ROOT to a Unreal Canvas storage root to round-trip the real canvas corpus."));
		return true;
	}

	const FString CanvasDir = FPaths::Combine(StorageRoot, TEXT("canvases"));
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(CanvasDir, TEXT("*.json")), /*Files*/ true, /*Directories*/ false);
	if (Files.IsEmpty())
	{
		AddInfo(FString::Printf(TEXT("SKIP: no canvases found under '%s'."), *CanvasDir));
		return true;
	}

	// Optional: write every saved document out so the corpus can be re-checked by the runtime that
	// actually consumes it. The case-collision bug got past this test because both sides of its
	// comparison went through the same reader; that is a structural blind spot, not a one-off, so the
	// corpus is made available to a second reader rather than trusted to this one.
	const FString DumpDir = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_ROUNDTRIP_DUMP"));

	int32 Checked = 0;
	int32 Unreadable = 0;
	int32 Unparseable = 0;
	int32 ByteIdentical = 0;
	int32 ReadOnly = 0;
	int32 CollidingFields = 0;
	int64 TotalBytes = 0;
	int64 TotalSavedBytes = 0;
	for (const FString& File : Files)
	{
		const FString Path = FPaths::Combine(CanvasDir, File);

		// Read the bytes here rather than letting the container do it: the corpus is the user's live
		// storage, and nothing in this test may hold a writable container over it. The in-memory
		// container makes that structural instead of a promise.
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *Path))
		{
			++Unreadable;
			AddWarning(FString::Printf(TEXT("unreadable: %s"), *File));
			continue;
		}

		const TSharedRef<FMemoryContainer> Container = MakeShared<FMemoryContainer>(Json);
		FUnrealCanvasBoardDoc Doc(Container);

		FText Error;
		if (!Doc.Load(Error))
		{
			// A canvas the web UI itself cannot parse is not this editor's failure. Reported as a
			// warning with a count, so a corpus full of them is visible without failing the run.
			++Unparseable;
			AddWarning(FString::Printf(TEXT("does not parse: %s (%s)"), *File, *Error.ToString()));
			continue;
		}

		// The corpus is where the size of the case-collision problem is measured. A canvas that trips
		// it is counted, not failed: the document is intact on disk precisely because the save was
		// refused, which is the designed behaviour. What would be a failure is a canvas that collides
		// and saves anyway.
		TArray<FString> Collisions;
		FUnrealCanvasBoardDoc::FindUnrepresentableFields(Json, Collisions);
		if (Collisions.Num() > 0)
		{
			++ReadOnly;
			CollidingFields += Collisions.Num();
			TestFalse(FString::Printf(TEXT("%s collides and is refused"), *File), Doc.CanSave());
			continue;
		}

		if (!UnrealCanvasTest::SaveNow(Doc, Error))
		{
			AddError(FString::Printf(TEXT("save failed: %s (%s)"), *File, *Error.ToString()));
			continue;
		}

		ExpectSemanticallyEqual(*this, File, Json, Container->Json);
		++Checked;

		if (!DumpDir.IsEmpty() && !FFileHelper::SaveStringToFile(Container->Json, *FPaths::Combine(DumpDir, File),
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			AddWarning(FString::Printf(TEXT("could not write the round-tripped copy of %s"), *File));
		}

		TotalBytes += Json.Len();
		TotalSavedBytes += Container->Json.Len();
		ByteIdentical += (Container->Json == Json) ? 1 : 0;

		// The reformat must happen exactly once. A save that is not a byte-level fixpoint churns the
		// file on every open forever, and that is the difference between "the native editor reformatted
		// this document once" and "nobody can ever tell what the native editor changed". Checked here
		// rather than only on the fixture because key order is the fragile part, and it is FJsonObject's
		// map iteration that decides it -- a property no fixture can vouch for at 283-canvas scale.
		const FString OnceSaved = Container->Json;
		FUnrealCanvasBoardDoc Reopened(Container);
		if (Reopened.Load(Error) && UnrealCanvasTest::SaveNow(Reopened, Error) && Container->Json != OnceSaved)
		{
			AddError(FString::Printf(TEXT("save is not a fixpoint: %s changes again on a second untouched save"), *File));
		}
	}

	AddInfo(FString::Printf(TEXT("Round-tripped %d/%d canvases (%.1f MB of JSON); %d unreadable, %d unparseable."),
		Checked, Files.Num(), static_cast<double>(TotalBytes) / (1024.0 * 1024.0), Unreadable, Unparseable));

	// The headline number for the one contract this editor cannot honour. Reported every run because
	// it moves with the corpus: it shrinks if Unreal Canvas stops writing both spellings, and it grows if
	// another node kind starts. Whichever way it goes, it should be a number somebody saw.
	AddInfo(FString::Printf(TEXT("Read-only (fields differing only by capitalisation): %d/%d canvases, %d field(s)."),
		ReadOnly, Files.Num(), CollidingFields));

	AddInfo(DumpDir.IsEmpty()
		? FString(TEXT("Set UNREALCANVAS_ROUNDTRIP_DUMP=<dir> to write the saved documents out for checking against a JavaScript reader."))
		: FString::Printf(TEXT("Saved documents written to %s -- check with scripts/slate-drive/json-roundtrip-check.mjs <corpus> <dir>."), *DumpDir));

	// Reported, not asserted. Semantic equality is the contract; byte equality is a separate and
	// weaker-but-useful property, because a save that rewrites every line makes "what did the native
	// editor actually change?" unanswerable by diff -- and that diff is the cheapest reassurance
	// anyone gets that coexistence is safe. The number is here so the answer is measured rather than
	// assumed, and so a regression in it is visible.
	AddInfo(FString::Printf(TEXT("Byte-identical after an untouched save: %d/%d; total size %.1f MB -> %.1f MB (%+.1f%%)."),
		ByteIdentical, Checked,
		static_cast<double>(TotalBytes) / (1024.0 * 1024.0),
		static_cast<double>(TotalSavedBytes) / (1024.0 * 1024.0),
		TotalBytes > 0 ? 100.0 * (static_cast<double>(TotalSavedBytes - TotalBytes) / static_cast<double>(TotalBytes)) : 0.0));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
