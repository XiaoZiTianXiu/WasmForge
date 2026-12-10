// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasContainerDisplay.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "UnrealCanvasChildCanvas.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasJsonRead.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Tests/UnrealCanvasTestManifest.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

/**
 * What a container node's body shows: the single resolved deliverable, and -- when there is none --
 * the recency-ranked grid of what is inside it.
 *
 * The fixtures below pin the rules that are easy to get subtly wrong (which traits exclude a node,
 * whether the tie-break counts document positions or eligible ones, where the nesting cap applies).
 * `RealCorpus` then runs both resolvers over every canvas on the machine and, with
 * UNREALCANVAS_GRID_DUMP set, writes the answers out for `scripts/slate-drive/grid-check.mjs` to diff
 * against the web UI's own `containerDisplayTargets.ts`.
 *
 * That second half is the load-bearing one, and the reason is the same one that made
 * UNREALCANVAS_ROUNDTRIP_DUMP necessary: these tests are C++ checking C++ written by the same reader, so
 * a rule misread from the web is misread identically on both sides of the assertion. Only the diff
 * against the TypeScript can see that class of error.
 */
namespace UnrealCanvasContainerDisplayTest
{
	TSharedPtr<FJsonObject> ParseObject(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		return FJsonSerializer::Deserialize(Reader, Object) ? Object : nullptr;
	}

	TArray<TSharedPtr<FJsonObject>> Objects(const TSharedPtr<FJsonObject>& Owner, const TCHAR* Field)
	{
		TArray<TSharedPtr<FJsonObject>> Out;
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (!Owner.IsValid() || !Owner->TryGetArrayField(Field, Array) || !Array)
		{
			return Out;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Array)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (Value.IsValid() && Value->TryGetObject(Object) && Object)
			{
				Out.Add(*Object);
			}
		}
		return Out;
	}

	/**
	 * A manifest carrying exactly the traits a fixture needs.
	 *
	 * Built from a literal rather than loaded, so the fixtures do not depend on the generated
	 * artifact being present -- and so a trait can be attached to a MADE-UP kind name, which is what
	 * lets the four exclusion rules be tested one at a time instead of through whichever real kinds
	 * happen to carry them today.
	 *
	 * Keyed by kind, so the order kinds land in the JSON is the map's rather than the caller's --
	 * which is fine, and only fine because nothing here reads a kind positionally: the parser indexes
	 * by name and every lookup goes through FindKind.
	 */
	FUnrealCanvasNodeKindManifest TraitManifest(const TMap<FString, TArray<FString>>& KindTraits)
	{
		FString Kinds;
		for (const TPair<FString, TArray<FString>>& Pair : KindTraits)
		{
			FString Traits;
			for (const FString& Trait : Pair.Value)
			{
				Traits += FString::Printf(TEXT("%s\"%s\""), Traits.IsEmpty() ? TEXT("") : TEXT(","), *Trait);
			}
			Kinds += FString::Printf(
				TEXT("%s{\"kind\":\"%s\",\"label\":\"%s\",\"category\":\"test\",\"color\":\"#808080\",\"pins\":[],\"traits\":[%s]}"),
				Kinds.IsEmpty() ? TEXT("") : TEXT(","), *Pair.Key, *Pair.Key, *Traits);
		}

		const FString Json = UnrealCanvasTest::AtCurrentSchemaVersion(FString::Printf(TEXT(R"JSON({
			"schemaVersion": 1,
			"categories": ["test"],
			"dataTypes": [{"name":"image","color":"#4B94E8"}],
			"compatibility": {
				"wiring": {"image":["image"]},
				"suggestion": {"image":["image"]},
				"bundleRule": "bothBundlesAndExactElementType",
				"objectRefCovariance": "sourceChainMustContainTargetLeaf"
			},
			"kinds": [%s]
		})JSON"), *Kinds));

		FUnrealCanvasNodeKindManifest Manifest;
		FText Error;
		Manifest.ParseFromJson(Json, Error);
		return Manifest;
	}

	/** One canvas id -> document map, built from literals, behind the lookup the resolvers take. */
	struct FCorpus
	{
		TMap<FString, TSharedPtr<FJsonObject>> Canvases;

		void Add(const FString& Id, const FString& Json)
		{
			Canvases.Add(Id, ParseObject(Json));
		}

		TSharedPtr<FJsonObject> Lookup(const FString& CanvasId) const
		{
			const TSharedPtr<FJsonObject>* Found = Canvases.Find(CanvasId);
			return Found ? *Found : nullptr;
		}
	};

	/**
	 * A node with `Count` result versions, the newest at `NewestTimestamp` -- the only two things the
	 * ranking reads.
	 *
	 * Timestamps ASCEND through the array, so the maximum is the last entry. The recency fixture below
	 * breaks that tie deliberately by putting the maximum first, which is what separates a "max over
	 * all versions" reading from a "read the newest one" reading.
	 */
	FString VersionedNode(const FString& Id, const FString& Kind, int32 Count, double NewestTimestamp)
	{
		FString Versions;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const double Timestamp = NewestTimestamp - (Count - 1 - Index) * 1000.0;
			Versions += FString::Printf(TEXT("%s{\"type\":\"result\",\"timestamp\":%.0f}"),
				Versions.IsEmpty() ? TEXT("") : TEXT(","), Timestamp);
		}
		return FString::Printf(TEXT("{\"id\":\"%s\",\"kind\":\"%s\",\"versions\":[%s]}"),
			*Id, *Kind, *Versions);
	}
}

// ── Eligibility ──────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasGridContentTest, "UnrealCanvas.ContainerDisplay.GridContent", UnrealCanvasTest::Flags)

bool FUnrealCanvasGridContentTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasContainerDisplayTest;

	// `HasOwnContent` counts ANY version, snapshots included -- broader than "has produced bytes",
	// and deliberately so: a container whose only version is a snapshot has been run, so it earns a
	// cell, and the grid then asks the snapshot's canvas what to draw.
	{
		TestFalse(TEXT("a node with nothing has no content"),
			UnrealCanvasContainerDisplay::HasOwnContent(ParseObject(TEXT(R"JSON({"id":"a","kind":"imageGenerator"})JSON"))));
		TestTrue(TEXT("one snapshot version is content"),
			UnrealCanvasContainerDisplay::HasOwnContent(ParseObject(TEXT(R"JSON({"versions":[{"type":"snapshot"}]})JSON"))));
		TestTrue(TEXT("a live result is content"),
			UnrealCanvasContainerDisplay::HasOwnContent(ParseObject(TEXT(R"JSON({"liveResult":{"timestamp":5}})JSON"))));
		TestTrue(TEXT("a legacy results entry is content"),
			UnrealCanvasContainerDisplay::HasOwnContent(ParseObject(TEXT(R"JSON({"results":[{}]})JSON"))));
		TestFalse(TEXT("empty arrays are not content"),
			UnrealCanvasContainerDisplay::HasOwnContent(ParseObject(TEXT(R"JSON({"versions":[],"results":[]})JSON"))));

		// And it is broader than HasProducedResult, which the single-deliverable walk uses. The two
		// disagreeing on a snapshot-only container is the point, not a wrinkle.
		TestFalse(TEXT("a snapshot is not produced bytes"),
			UnrealCanvasContainerDisplay::HasProducedResult(
				ParseObject(TEXT(R"JSON({"versions":[{"type":"snapshot"}]})JSON"))));
	}

	// Recency is a max over every version, not the last one, and the live result competes with them.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(TEXT(R"JSON({
			"versions": [{"timestamp": 900}, {"timestamp": 300}],
			"liveResult": {"timestamp": 500}
		})JSON"));
		TestEqual(TEXT("recency is the maximum, wherever it sits"),
			UnrealCanvasContainerDisplay::NodeRecency(Node), 900.0);

		const TSharedPtr<FJsonObject> Live = ParseObject(TEXT(R"JSON({
			"versions": [{"timestamp": 100}],
			"liveResult": {"timestamp": 700}
		})JSON"));
		TestEqual(TEXT("a live result can be the maximum"),
			UnrealCanvasContainerDisplay::NodeRecency(Live), 700.0);
		TestEqual(TEXT("nothing dated is zero"),
			UnrealCanvasContainerDisplay::NodeRecency(ParseObject(TEXT(R"JSON({"versions":[{}]})JSON"))), 0.0);
	}

	// The four excluding traits, each on its own kind so whichever one breaks names itself. A node
	// carrying content AND an excluding trait is still excluded -- the exclusion runs first.
	{
		const FUnrealCanvasNodeKindManifest Manifest = TraitManifest({
			{TEXT("port"), {TEXT("isCanvasPort")}},
			{TEXT("konst"), {TEXT("isConstant")}},
			{TEXT("statik"), {TEXT("staticValueSource")}},
			{TEXT("inert"), {TEXT("noExecution")}},
			{TEXT("gen"), {}},
		});
		TestTrue(TEXT("the fixture manifest parsed"), Manifest.IsValid());

		FCorpus Corpus;
		auto Lookup = [&Corpus](const FString& Id) { return Corpus.Lookup(Id); };
		const UnrealCanvasContainerDisplay::FCanvasLookup Bound(Lookup);

		for (const TCHAR* Kind : {TEXT("port"), TEXT("konst"), TEXT("statik"), TEXT("inert")})
		{
			const TSharedPtr<FJsonObject> Node = ParseObject(FString::Printf(
				TEXT(R"JSON({"id":"n","kind":"%s","versions":[{"type":"result","timestamp":1}]})JSON"), Kind));
			TestFalse(FString::Printf(TEXT("%ls is excluded even holding a version"), Kind),
				UnrealCanvasContainerDisplay::HasGridContent(Node, Bound, &Manifest));
		}

		const TSharedPtr<FJsonObject> Gen = ParseObject(
			TEXT(R"JSON({"id":"n","kind":"gen","versions":[{"type":"result","timestamp":1}]})JSON"));
		TestTrue(TEXT("an ordinary kind with a version is eligible"),
			UnrealCanvasContainerDisplay::HasGridContent(Gen, Bound, &Manifest));

		// A kind the manifest has never heard of is NOT excluded. A manifest from a newer web build
		// names kinds this build cannot know, and the failure that matters is a real result going
		// undrawn -- not a spare tile.
		const TSharedPtr<FJsonObject> Unknown = ParseObject(
			TEXT(R"JSON({"id":"n","kind":"kindFromTheFuture","versions":[{"type":"result","timestamp":1}]})JSON"));
		TestTrue(TEXT("an unknown kind is not excluded"),
			UnrealCanvasContainerDisplay::HasGridContent(Unknown, Bound, &Manifest));

		// No manifest at all is the first-canvas-of-a-session state, and it excludes nothing. The
		// header documents the cost (122 extra cells on the reference corpus); this asserts the
		// behaviour so it stays a documented degradation rather than an accident.
		TestTrue(TEXT("without a manifest nothing is excluded"),
			UnrealCanvasContainerDisplay::HasGridContent(
				ParseObject(TEXT(R"JSON({"id":"n","kind":"port","versions":[{"type":"result","timestamp":1}]})JSON")),
				Bound, nullptr));
	}

	return true;
}

// ── Recursion, ranking and the caps ──────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasGridResolveTest, "UnrealCanvas.ContainerDisplay.ResolveGrid", UnrealCanvasTest::Flags)

bool FUnrealCanvasGridResolveTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasContainerDisplayTest;

	const FUnrealCanvasNodeKindManifest Manifest = TraitManifest({
		{TEXT("subgraph"), {TEXT("hasChildCanvas")}},
		{TEXT("subcanvas"), {TEXT("hasChildCanvas"), TEXT("noExecution")}},
		{TEXT("canvasOutput"), {TEXT("isCanvasPort"), TEXT("noExecution")}},
		{TEXT("gen"), {}},
	});
	TestTrue(TEXT("the fixture manifest parsed"), Manifest.IsValid());

	// FIntPoint has no TestEqual overload, and asserting the pair as one value would report
	// "expected 2x2" without saying which axis moved.
	auto TestLayout = [this](const FString& What, FIntPoint Actual, int32 Columns, int32 Rows)
	{
		TestEqual(What + TEXT(": columns"), Actual.X, Columns);
		TestEqual(What + TEXT(": rows"), Actual.Y, Rows);
	};

	// Ranking: recency descending, ties broken by position among the ELIGIBLE nodes.
	{
		FCorpus Corpus;
		Corpus.Add(TEXT("child"), FString::Printf(TEXT(R"JSON({"id":"child","nodes":[%s,%s,%s,%s],"edges":[]})JSON"),
			*VersionedNode(TEXT("old"), TEXT("gen"), 2, 1000.0),
			// Excluded, and sitting BETWEEN the two tied nodes: numbering before the filter would push
			// tieB's index one past tieA's, which this fixture would catch. A port placed at the end
			// would prove nothing.
			TEXT(R"JSON({"id":"port","kind":"canvasOutput","versions":[{"type":"result","timestamp":9999}]})JSON"),
			*VersionedNode(TEXT("tieA"), TEXT("gen"), 1, 5000.0),
			*VersionedNode(TEXT("tieB"), TEXT("gen"), 1, 5000.0)));

		auto Lookup = [&Corpus](const FString& Id) { return Corpus.Lookup(Id); };
		const UnrealCanvasContainerDisplay::FGridResolution Grid = UnrealCanvasContainerDisplay::ResolveGrid(
			TEXT("child"), UnrealCanvasContainerDisplay::FCanvasLookup(Lookup), &Manifest);

		TestEqual(TEXT("the port is not a cell"), Grid.Cells.Num(), 3);
		if (Grid.Cells.Num() == 3)
		{
			TestEqual(TEXT("newest first"), Grid.Cells[0].NodeId, FString(TEXT("tieA")));
			TestEqual(TEXT("ties keep document order among eligible nodes"), Grid.Cells[1].NodeId, FString(TEXT("tieB")));
			TestEqual(TEXT("oldest last"), Grid.Cells[2].NodeId, FString(TEXT("old")));
			TestEqual(TEXT("a plain cell displays itself"), Grid.Cells[0].DisplayNodeId, FString(TEXT("tieA")));
			TestEqual(TEXT("in its own canvas"), Grid.Cells[0].DisplayCanvasId, FString(TEXT("child")));
			TestTrue(TEXT("and hosts no mini-grid"), Grid.Cells[0].NestedCanvasId.IsEmpty());
		}
		TestEqual(TEXT("nothing was missing"), Grid.MissingCanvasIds.Num(), 0);
	}

	// The cell cap. Ten eligible nodes yield six cells, and they are the six newest.
	{
		FString Nodes;
		for (int32 Index = 0; Index < 10; ++Index)
		{
			Nodes += FString::Printf(TEXT("%s%s"), Index == 0 ? TEXT("") : TEXT(","),
				*VersionedNode(FString::Printf(TEXT("n%d"), Index), TEXT("gen"), 1, 1000.0 + Index * 100.0));
		}
		FCorpus Corpus;
		Corpus.Add(TEXT("child"), FString::Printf(TEXT(R"JSON({"nodes":[%s],"edges":[]})JSON"), *Nodes));

		auto Lookup = [&Corpus](const FString& Id) { return Corpus.Lookup(Id); };
		const UnrealCanvasContainerDisplay::FGridResolution Grid = UnrealCanvasContainerDisplay::ResolveGrid(
			TEXT("child"), UnrealCanvasContainerDisplay::FCanvasLookup(Lookup), &Manifest);

		TestEqual(TEXT("capped at MaxGridCells"), Grid.Cells.Num(), UnrealCanvasContainerDisplay::MaxGridCells);
		if (Grid.Cells.Num() == UnrealCanvasContainerDisplay::MaxGridCells)
		{
			TestEqual(TEXT("and it keeps the newest"), Grid.Cells[0].NodeId, FString(TEXT("n9")));
			TestEqual(TEXT("down to the sixth newest"), Grid.Cells[5].NodeId, FString(TEXT("n4")));
		}
	}

	// A container with no content of its own earns a cell through what is INSIDE it, and only while
	// the depth cap allows the walk. `subcanvas` also carries noExecution, which is what makes the
	// trait exclusion running BEFORE the recursion visible: it is excluded outright even though its
	// child holds exactly the same result that qualifies its neighbour.
	{
		FCorpus Corpus;
		Corpus.Add(TEXT("outer"), TEXT(R"JSON({"nodes":[
			{"id":"empty","kind":"subgraph","params":{"subgraphId":"inner"}},
			{"id":"hollow","kind":"subgraph","params":{"subgraphId":"barren"}},
			{"id":"inert","kind":"subcanvas","params":{"subgraphId":"inner"}}
		],"edges":[]})JSON"));
		Corpus.Add(TEXT("inner"), FString::Printf(TEXT(R"JSON({"nodes":[%s],"edges":[]})JSON"),
			*VersionedNode(TEXT("deep"), TEXT("gen"), 1, 4200.0)));
		Corpus.Add(TEXT("barren"), TEXT(R"JSON({"nodes":[{"id":"nada","kind":"gen"}],"edges":[]})JSON"));

		auto Lookup = [&Corpus](const FString& Id) { return Corpus.Lookup(Id); };
		const UnrealCanvasContainerDisplay::FCanvasLookup Bound(Lookup);
		const UnrealCanvasContainerDisplay::FGridResolution Grid =
			UnrealCanvasContainerDisplay::ResolveGrid(TEXT("outer"), Bound, &Manifest);

		TestEqual(TEXT("only the container with something inside it is a cell"), Grid.Cells.Num(), 1);
		if (Grid.Cells.Num() == 1)
		{
			TestEqual(TEXT("and it is the one whose child holds a result"), Grid.Cells[0].NodeId, FString(TEXT("empty")));
			TestEqual(TEXT("a cell under the cap can host a mini-grid"),
				Grid.Cells[0].NestedCanvasId, FString(TEXT("inner")));
			// Nothing is wired into `inner`'s output, so the cell's display node stays the container
			// itself -- the mini-grid is what will draw, not a hopped-to producer.
			TestEqual(TEXT("an unwired container displays itself"), Grid.Cells[0].DisplayNodeId, FString(TEXT("empty")));
		}

		// At the cap the same canvas yields nothing: the recursion that found `deep` is what stops,
		// and a cell whose only claim was a descendant loses it.
		const UnrealCanvasContainerDisplay::FGridResolution AtCap = UnrealCanvasContainerDisplay::ResolveGrid(
			TEXT("outer"), Bound, &Manifest, UnrealCanvasContainerDisplay::MaxNestedGridDepth);
		TestEqual(TEXT("at the depth cap a container with only inner content is not a cell"), AtCap.Cells.Num(), 0);
	}

	// A WIRED container hops: the cell shows the inner producer's result, resolved against the canvas
	// that HOLDS it -- which is not the canvas the cell lives in, and the result cache is keyed by it.
	{
		FCorpus Corpus;
		Corpus.Add(TEXT("outer"), TEXT(R"JSON({"nodes":[
			{"id":"wired","kind":"subgraph","params":{"subgraphId":"inner"}}
		],"edges":[]})JSON"));
		Corpus.Add(TEXT("inner"), TEXT(R"JSON({"nodes":[
			{"id":"maker","kind":"gen","versions":[{"type":"result","timestamp":77}],
			 "pins":[{"id":"out","direction":"output","name":"image"}]},
			{"id":"port","kind":"canvasOutput","position":{"x":0,"y":0},
			 "pins":[{"id":"in","direction":"input","name":"Image"}]}
		],"edges":[{"sourceNodeId":"maker","sourcePinId":"out","targetNodeId":"port","targetPinId":"in"}]})JSON"));

		auto Lookup = [&Corpus](const FString& Id) { return Corpus.Lookup(Id); };
		const UnrealCanvasContainerDisplay::FGridResolution Grid = UnrealCanvasContainerDisplay::ResolveGrid(
			TEXT("outer"), UnrealCanvasContainerDisplay::FCanvasLookup(Lookup), &Manifest);

		TestEqual(TEXT("the wired container is a cell"), Grid.Cells.Num(), 1);
		if (Grid.Cells.Num() == 1)
		{
			TestEqual(TEXT("the cell draws the inner producer"), Grid.Cells[0].DisplayNodeId, FString(TEXT("maker")));
			TestEqual(TEXT("resolved against the canvas holding it"), Grid.Cells[0].DisplayCanvasId, FString(TEXT("inner")));
			TestEqual(TEXT("while the cell itself is still the container"), Grid.Cells[0].NodeId, FString(TEXT("wired")));
		}
	}

	// An unfetched document is reported as an id to ask for, not swallowed -- and every one of them,
	// because six cells can each need a different canvas and answering one per rebuild would take six
	// rebuilds to settle a grid that is on screen now.
	{
		FCorpus Corpus;
		Corpus.Add(TEXT("outer"), TEXT(R"JSON({"nodes":[
			{"id":"a","kind":"subgraph","params":{"subgraphId":"absentA"}},
			{"id":"b","kind":"subgraph","params":{"subgraphId":"absentB"}}
		],"edges":[]})JSON"));

		auto Lookup = [&Corpus](const FString& Id) { return Corpus.Lookup(Id); };
		const UnrealCanvasContainerDisplay::FCanvasLookup Bound(Lookup);

		const UnrealCanvasContainerDisplay::FGridResolution Grid =
			UnrealCanvasContainerDisplay::ResolveGrid(TEXT("outer"), Bound, &Manifest);
		TestEqual(TEXT("both unfetched children are named"), Grid.MissingCanvasIds.Num(), 2);
		TestTrue(TEXT("the first by id"), Grid.MissingCanvasIds.Contains(TEXT("absentA")));
		TestTrue(TEXT("the second too"), Grid.MissingCanvasIds.Contains(TEXT("absentB")));

		const UnrealCanvasContainerDisplay::FGridResolution Root =
			UnrealCanvasContainerDisplay::ResolveGrid(TEXT("nowhere"), Bound, &Manifest);
		TestTrue(TEXT("an unfetched root canvas yields no cells"), Root.IsEmpty());
		TestTrue(TEXT("and names itself"), Root.MissingCanvasIds.Contains(TEXT("nowhere")));
	}

	// The layout table. Authored judgement rather than arithmetic -- the two aspect thresholds are not
	// derivable from anything -- so it is asserted as a table.
	{
		TestLayout(TEXT("nothing is one cell"), UnrealCanvasContainerDisplay::ChooseGridLayout(0, 1.5f), 1, 1);
		TestLayout(TEXT("one is one"), UnrealCanvasContainerDisplay::ChooseGridLayout(1, 0.4f), 1, 1);
		TestLayout(TEXT("two side by side when wide"), UnrealCanvasContainerDisplay::ChooseGridLayout(2, 1.6f), 2, 1);
		TestLayout(TEXT("two stacked when tall"), UnrealCanvasContainerDisplay::ChooseGridLayout(2, 0.6f), 1, 2);
		TestLayout(TEXT("three in a row from 1.4 up"), UnrealCanvasContainerDisplay::ChooseGridLayout(3, 1.4f), 3, 1);
		TestLayout(TEXT("three just below 1.4 fill a 2x2"), UnrealCanvasContainerDisplay::ChooseGridLayout(3, 1.39f), 2, 2);
		TestLayout(TEXT("four is a square at any aspect"), UnrealCanvasContainerDisplay::ChooseGridLayout(4, 3.0f), 2, 2);
		TestLayout(TEXT("six is 3x2 when wide"), UnrealCanvasContainerDisplay::ChooseGridLayout(6, 1.0f), 3, 2);
		TestLayout(TEXT("five is 2x3 when tall"), UnrealCanvasContainerDisplay::ChooseGridLayout(5, 0.99f), 2, 3);
		// A count above the cap cannot reach a real grid -- ResolveGrid truncates first -- but the
		// function is public, so it answers rather than dividing by a row count it never chose.
		TestLayout(TEXT("above the cap falls in the same bucket as six"),
			UnrealCanvasContainerDisplay::ChooseGridLayout(20, 1.0f), 3, 2);
	}

	return true;
}

// ── The real corpus ──────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasContainerDisplayCorpusTest, "UnrealCanvas.ContainerDisplay.RealCorpus", UnrealCanvasTest::Flags)

bool FUnrealCanvasContainerDisplayCorpusTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasContainerDisplayTest;

	const FString StorageRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_STORAGE_ROOT"));
	if (StorageRoot.IsEmpty())
	{
		AddInfo(TEXT("SKIP: set UNREALCANVAS_STORAGE_ROOT to a Unreal Canvas storage root to sweep the real container corpus."));
		return true;
	}

	const FString CanvasDir = FPaths::Combine(StorageRoot, TEXT("canvases"));
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(CanvasDir, TEXT("*.json")), /*Files*/ true, /*Directories*/ false);
	if (Files.IsEmpty())
	{
		AddInfo(FString::Printf(TEXT("SKIP: no canvases found under '%ls'."), *CanvasDir));
		return true;
	}

	// The manifest supplies the excluding traits, and without it this would sweep a measurably
	// different algorithm than the editor runs (122 extra cells, per the header) -- so its absence is
	// a skip, not a silent pass on a weaker rule.
	const FString GitRepo = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_GIT_REPO"));
	FUnrealCanvasNodeKindManifest Manifest;
	if (!GitRepo.IsEmpty())
	{
		FString ManifestJson;
		const FString ManifestPath = FPaths::Combine(GitRepo, UE::UnrealCanvas::ExternalNames::ServerCrateFolderName, TEXT("src/routes/meta/node-kinds.json"));
		FText Error;
		if (FFileHelper::LoadFileToString(ManifestJson, *ManifestPath))
		{
			Manifest.ParseFromJson(ManifestJson, Error);
		}
	}
	if (!Manifest.IsValid())
	{
		AddInfo(TEXT("SKIP: set UNREALCANVAS_GIT_REPO to the Unreal Canvas worktree so node-kinds.json can supply "
			"the excluding traits."));
		return true;
	}

	// Lazily parsed and cached. The walk reaches arbitrary child canvases, so a map keyed by id is
	// the shape it needs -- but this corpus is ~130 MB of JSON and the grid only ever touches a
	// handful of documents per container, so parsing all of it up front would cost about a gigabyte
	// of DOM for nothing. `Absent` is remembered too, so a canvas referenced by forty nodes is looked
	// for on disk once.
	TMap<FString, TSharedPtr<FJsonObject>> Loaded;
	TSet<FString> Absent;
	auto Lookup = [&CanvasDir, &Loaded, &Absent](const FString& CanvasId) -> TSharedPtr<FJsonObject>
	{
		if (CanvasId.IsEmpty() || Absent.Contains(CanvasId))
		{
			return nullptr;
		}
		if (const TSharedPtr<FJsonObject>* Found = Loaded.Find(CanvasId))
		{
			return *Found;
		}
		FString Json;
		const FString Path = FPaths::Combine(CanvasDir, CanvasId + TEXT(".json"));
		const TSharedPtr<FJsonObject> Root = FFileHelper::LoadFileToString(Json, *Path) ? ParseObject(Json) : nullptr;
		if (!Root.IsValid())
		{
			Absent.Add(CanvasId);
			return nullptr;
		}
		Loaded.Add(CanvasId, Root);
		return Root;
	};
	const UnrealCanvasContainerDisplay::FCanvasLookup Bound(Lookup);

	const FString DumpPath = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_GRID_DUMP"));
	TArray<TSharedPtr<FJsonValue>> Dump;

	int32 Containers = 0;
	int32 ResolvedSingle = 0;
	int32 WithGridCells = 0;
	int32 EmptyGrids = 0;
	int32 MissingChildren = 0;
	int32 CellsTotal = 0;
	int32 CellsHopped = 0;
	int32 CellsNested = 0;

	for (const FString& File : Files)
	{
		const FString ParentId = FPaths::GetBaseFilename(File);
		const TSharedPtr<FJsonObject> Parent = Lookup(ParentId);
		if (!Parent.IsValid())
		{
			AddError(FString::Printf(TEXT("canvas '%ls' is on disk but did not parse"), *ParentId));
			continue;
		}

		for (const TSharedPtr<FJsonObject>& Node : Objects(Parent, TEXT("nodes")))
		{
			const FString ChildCanvasId = UnrealCanvasChildCanvas::ResolveLiveId(Node);
			if (ChildCanvasId.IsEmpty())
			{
				continue;
			}
			++Containers;

			const UnrealCanvasContainerDisplay::FResult Single = UnrealCanvasContainerDisplay::Resolve(Node, Bound);
			if (Single.IsResolved())
			{
				++ResolvedSingle;
			}
			// Counted, not asserted: a container pointing at a canvas that is not on disk is a fact
			// about the corpus (a deleted child), and scoring it as a resolver failure would bury the
			// real ones. It is also why a live probe can legitimately draw an empty grid.
			if (!Lookup(ChildCanvasId).IsValid())
			{
				++MissingChildren;
			}

			// Resolved unconditionally, including for containers whose single output resolved and so
			// will never draw a grid. The editor's exclusivity is a UI rule (SUnrealCanvasNode takes one
			// branch or the other); gating the sweep on it would leave most of the corpus's
			// containers outside the only check that compares this arithmetic against the web's.
			const UnrealCanvasContainerDisplay::FGridResolution Grid =
				UnrealCanvasContainerDisplay::ResolveGrid(ChildCanvasId, Bound, &Manifest);
			(Grid.Cells.Num() > 0 ? WithGridCells : EmptyGrids) += 1;
			CellsTotal += Grid.Cells.Num();

			TArray<TSharedPtr<FJsonValue>> Cells;
			for (const UnrealCanvasContainerDisplay::FGridCell& Cell : Grid.Cells)
			{
				if (Cell.DisplayNodeId != Cell.NodeId)
				{
					++CellsHopped;
				}
				if (!Cell.NestedCanvasId.IsEmpty())
				{
					++CellsNested;
				}

				const TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("node"), Cell.NodeId);
				Entry->SetStringField(TEXT("displayCanvas"), Cell.DisplayCanvasId);
				Entry->SetStringField(TEXT("displayNode"), Cell.DisplayNodeId);
				Entry->SetStringField(TEXT("nested"), Cell.NestedCanvasId);
				Cells.Add(MakeShared<FJsonValueObject>(Entry));
			}

			if (DumpPath.IsEmpty())
			{
				continue;
			}

			const TSharedPtr<FJsonObject> Record = MakeShared<FJsonObject>();
			Record->SetStringField(TEXT("canvas"), ParentId);
			Record->SetStringField(TEXT("node"), UnrealCanvasJson::ReadString(Node, TEXT("id")));
			Record->SetStringField(TEXT("kind"), UnrealCanvasJson::ReadString(Node, TEXT("kind")));
			Record->SetStringField(TEXT("child"), ChildCanvasId);
			Record->SetStringField(TEXT("resolvedCanvas"), Single.IsResolved() ? Single.SourceCanvasId : FString());
			Record->SetStringField(TEXT("resolvedNode"), Single.IsResolved() ? Single.SourceNodeId : FString());
			Record->SetArrayField(TEXT("cells"), Cells);
			Dump.Add(MakeShared<FJsonValueObject>(Record));
		}
	}

	AddInfo(FString::Printf(
		TEXT("corpus: %d canvases listed, %d parsed, %d referenced ids absent from disk"),
		Files.Num(), Loaded.Num(), Absent.Num()));
	AddInfo(FString::Printf(
		TEXT("containers: %d -- %d resolve a single output, %d have grid cells, %d grids empty, %d point at a missing canvas"),
		Containers, ResolvedSingle, WithGridCells, EmptyGrids, MissingChildren));
	AddInfo(FString::Printf(
		TEXT("cells: %d total, %d hop to an inner producer, %d can host a nested mini-grid"),
		CellsTotal, CellsHopped, CellsNested));

	// Not an assertion about the numbers, which are this machine's; an assertion that the sweep ran.
	// A corpus test that silently examined nothing is the failure this catches.
	TestTrue(TEXT("the corpus holds containers to sweep"), Containers > 0);

	if (!DumpPath.IsEmpty())
	{
		FString Json;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Json);
		FJsonSerializer::Serialize(Dump, Writer);
		if (FFileHelper::SaveStringToFile(Json, *DumpPath))
		{
			AddInfo(FString::Printf(TEXT("wrote %d container records to '%ls' -- diff with "
				"scripts/slate-drive/grid-check.mjs"), Dump.Num(), *DumpPath));
		}
		else
		{
			AddError(FString::Printf(TEXT("could not write the grid dump to '%ls'"), *DumpPath));
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
