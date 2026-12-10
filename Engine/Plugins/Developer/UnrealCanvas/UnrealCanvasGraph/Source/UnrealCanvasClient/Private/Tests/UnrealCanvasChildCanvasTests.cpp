// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasChildCanvas.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * The child-canvas pointer rule.
 *
 * Double-click navigation is only as trustworthy as its answer to "which canvas does this node
 * point at", and that answer has three plausible sources in a real document (a param, a legacy
 * field, an active snapshot version). The web UI settled on one of them; these tests hold the C++
 * to the same one, and the corpus test below keeps the *reason* for that choice measurable rather
 * than remembered -- if the corpus ever grows a container whose only pointer is a snapshot, the
 * rule needs revisiting and this is where that shows up.
 */
namespace UnrealCanvasChildCanvasTest
{
	TSharedPtr<FJsonObject> Parse(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		FJsonSerializer::Deserialize(Reader, Object);
		return Object;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasChildCanvasResolveTest, "UnrealCanvas.ChildCanvas.ResolveLiveId", UnrealCanvasTest::Flags)

bool FUnrealCanvasChildCanvasResolveTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasChildCanvasTest;

	// A null node is not an error case to guard at every call site: nodes come out of a parsed
	// document, and a truncated one is a thing that happens.
	TestEqual(TEXT("null node has no child"), UnrealCanvasChildCanvas::ResolveLiveId(nullptr), FString());

	TestEqual(TEXT("plain node has no child"),
		UnrealCanvasChildCanvas::ResolveLiveId(Parse(TEXT(R"({"id":"n1","kind":"imageGenerator"})"))),
		FString());

	TestEqual(TEXT("node with params but no pointer has no child"),
		UnrealCanvasChildCanvas::ResolveLiveId(Parse(TEXT(R"({"id":"n1","params":{"prompt":"hi"}})"))),
		FString());

	TestEqual(TEXT("params.subgraphId is the live pointer"),
		UnrealCanvasChildCanvas::ResolveLiveId(Parse(TEXT(R"({"id":"n1","params":{"subgraphId":"child-a"}})"))),
		FString(TEXT("child-a")));

	TestEqual(TEXT("bare subgraphId is the legacy location"),
		UnrealCanvasChildCanvas::ResolveLiveId(Parse(TEXT(R"({"id":"n1","subgraphId":"child-b"})"))),
		FString(TEXT("child-b")));

	// The ordering that matters: a document carrying both is a node saved by an old client and
	// re-pointed by a new one, and the param is what the new one keeps current.
	TestEqual(TEXT("params wins over legacy"),
		UnrealCanvasChildCanvas::ResolveLiveId(
			Parse(TEXT(R"({"id":"n1","subgraphId":"stale","params":{"subgraphId":"live"}})"))),
		FString(TEXT("live")));

	// An empty string is not a pointer. The web's `typeof x === "string" && x` says the same thing,
	// and without this an emptied param would shadow a perfectly good legacy field.
	TestEqual(TEXT("empty param falls through to legacy"),
		UnrealCanvasChildCanvas::ResolveLiveId(
			Parse(TEXT(R"({"id":"n1","subgraphId":"child-c","params":{"subgraphId":""}})"))),
		FString(TEXT("child-c")));

	// Snapshot versions are history. A navigation surface that offered them would be offering to
	// open retired copies of the child canvas.
	TestEqual(TEXT("snapshot versions are not a live pointer"),
		UnrealCanvasChildCanvas::ResolveLiveId(Parse(TEXT(
			R"({"id":"n1","versions":[{"type":"snapshot","canvasId":"old-1"},{"type":"snapshot","canvasId":"old-2"}]})"))),
		FString());

	// The Subscript node's hidden canvas is deliberately excluded, matching the web: it is derived
	// machinery rather than a surface anyone authored, and if it ever becomes something to show it
	// wants its own affordance rather than this one.
	TestEqual(TEXT("subscript hidden canvas is not navigable"),
		UnrealCanvasChildCanvas::ResolveLiveId(Parse(TEXT(R"({"id":"n1","params":{"_scriptCanvasId":"hidden"}})"))),
		FString());

	// Nothing here asks what kind the node is. Asserted rather than assumed, because "gate on the
	// document, not the kind" is the property that lets a new container kind navigate for free.
	TestEqual(TEXT("a kind the manifest never heard of still navigates"),
		UnrealCanvasChildCanvas::ResolveLiveId(
			Parse(TEXT(R"({"id":"n1","kind":"someFutureContainer","params":{"subgraphId":"child-d"}})"))),
		FString(TEXT("child-d")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasChildCanvasCorpusTest, "UnrealCanvas.ChildCanvas.RealCorpus", UnrealCanvasTest::Flags)

bool FUnrealCanvasChildCanvasCorpusTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasChildCanvasTest;

	// The rule above drops two fallbacks the schema technically allows (legacy-only nodes, and the
	// active snapshot's canvasId). That is a claim about real documents, so it is measured against
	// real documents rather than argued. Opt-in and self-reporting, like every other corpus test
	// here: a skipped corpus must never look like a passed one.
	const FString StorageRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_STORAGE_ROOT"));
	if (StorageRoot.IsEmpty())
	{
		AddInfo(TEXT("SKIP: set UNREALCANVAS_STORAGE_ROOT to a Unreal Canvas storage root to census the real canvas corpus."));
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

	// Which canvases exist, so a pointer at a canvas that is gone can be told apart from a pointer
	// this resolver failed to read. They are different problems with different owners.
	TSet<FString> KnownCanvasIds;
	for (const FString& File : Files)
	{
		KnownCanvasIds.Add(FPaths::GetBaseFilename(File));
	}

	int32 Canvases = 0;
	int32 Nodes = 0;
	int32 FromParams = 0;
	int32 LegacyOnly = 0;
	int32 SnapshotOnly = 0;
	int32 HiddenScriptCanvases = 0;
	int32 DisagreesWithActiveSnapshot = 0;
	int32 PointsAtMissingCanvas = 0;

	for (const FString& File : Files)
	{
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *FPaths::Combine(CanvasDir, File)))
		{
			continue;
		}

		const TSharedPtr<FJsonObject> Root = Parse(Json);
		if (!Root.IsValid())
		{
			continue;
		}

		++Canvases;

		const TArray<TSharedPtr<FJsonValue>>* NodeArray = nullptr;
		if (!Root->TryGetArrayField(TEXT("nodes"), NodeArray) || !NodeArray)
		{
			continue;
		}

		for (const TSharedPtr<FJsonValue>& Value : *NodeArray)
		{
			const TSharedPtr<FJsonObject>* NodeRef = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(NodeRef) || !NodeRef)
			{
				continue;
			}
			const TSharedPtr<FJsonObject>& Node = *NodeRef;
			++Nodes;

			// What the four candidate sources say about this node, gathered independently of the
			// resolver so the resolver can be checked against them rather than compared to itself.
			FString ParamsPointer;
			FString HiddenScriptCanvas;
			const TSharedPtr<FJsonObject>* Params = nullptr;
			if (Node->TryGetObjectField(TEXT("params"), Params) && Params)
			{
				(*Params)->TryGetStringField(TEXT("subgraphId"), ParamsPointer);
				(*Params)->TryGetStringField(TEXT("_scriptCanvasId"), HiddenScriptCanvas);
			}

			FString LegacyPointer;
			Node->TryGetStringField(TEXT("subgraphId"), LegacyPointer);

			// The active snapshot: `activeVersionIndex` indexes `versions[]`, and a snapshot version
			// names the canvas that version captured.
			FString ActiveSnapshotCanvas;
			const TArray<TSharedPtr<FJsonValue>>* Versions = nullptr;
			if (Node->TryGetArrayField(TEXT("versions"), Versions) && Versions)
			{
				int32 ActiveIndex = INDEX_NONE;
				if (Node->TryGetNumberField(TEXT("activeVersionIndex"), ActiveIndex)
					&& Versions->IsValidIndex(ActiveIndex))
				{
					const TSharedPtr<FJsonObject>* Version = nullptr;
					if ((*Versions)[ActiveIndex]->TryGetObject(Version) && Version)
					{
						FString Type;
						(*Version)->TryGetStringField(TEXT("type"), Type);
						if (Type == TEXT("snapshot"))
						{
							(*Version)->TryGetStringField(TEXT("canvasId"), ActiveSnapshotCanvas);
						}
					}
				}
			}

			if (!HiddenScriptCanvas.IsEmpty())
			{
				++HiddenScriptCanvases;
			}

			const FString Resolved = UnrealCanvasChildCanvas::ResolveLiveId(Node);

			// The resolver must never invent, reorder or drop: this is the actual assertion, and it
			// holds on any corpus rather than only on this machine's.
			const FString Expected = !ParamsPointer.IsEmpty() ? ParamsPointer : LegacyPointer;
			if (Resolved != Expected)
			{
				AddError(FString::Printf(
					TEXT("%s: node resolved '%s' but params/legacy say '%s'"), *File, *Resolved, *Expected));
			}

			if (!ParamsPointer.IsEmpty())
			{
				++FromParams;
				if (!ActiveSnapshotCanvas.IsEmpty() && ActiveSnapshotCanvas != ParamsPointer)
				{
					++DisagreesWithActiveSnapshot;
				}
			}
			else if (!LegacyPointer.IsEmpty())
			{
				++LegacyOnly;
			}
			else if (!ActiveSnapshotCanvas.IsEmpty())
			{
				// The one shape that would justify the fallback this resolver deliberately omits: a
				// container the user can see and cannot enter.
				++SnapshotOnly;
			}

			if (!Resolved.IsEmpty() && !KnownCanvasIds.Contains(Resolved))
			{
				++PointsAtMissingCanvas;
			}
		}
	}

	AddInfo(FString::Printf(
		TEXT("%d canvases, %d nodes: %d live pointers (%d legacy-only, %d snapshot-only), %d hidden script canvases."),
		Canvases, Nodes, FromParams, LegacyOnly, SnapshotOnly, HiddenScriptCanvases));
	AddInfo(FString::Printf(
		TEXT("Live pointer disagrees with the active snapshot on %d node(s); %d pointer(s) name a canvas not on disk."),
		DisagreesWithActiveSnapshot, PointsAtMissingCanvas));

	if (SnapshotOnly > 0)
	{
		// Not a failure -- the resolver behaves exactly as designed -- but it is the trigger for
		// revisiting the design, so it is loud rather than buried in the census line above.
		AddWarning(FString::Printf(
			TEXT("%d container(s) point at a child ONLY through an active snapshot version, so they cannot be entered. "
				 "If this is not zero, the snapshot fallback the resolver omits now has a case to serve."),
			SnapshotOnly));
	}

	if (PointsAtMissingCanvas > 0)
	{
		// A document-integrity problem rather than a resolver one: entering such a node shows the
		// navigation failure message, which is the honest outcome.
		AddWarning(FString::Printf(
			TEXT("%d node(s) point at a child canvas that is not in this storage root."), PointsAtMissingCanvas));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
