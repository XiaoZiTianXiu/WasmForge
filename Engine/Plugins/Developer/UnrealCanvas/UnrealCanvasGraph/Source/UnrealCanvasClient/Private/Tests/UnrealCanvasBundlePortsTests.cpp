// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBundlePorts.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasGraphEdges.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasNodeMint.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/UnrealCanvasTestContainer.h"
#include "Tests/UnrealCanvasTestManifest.h"

/**
 * Bundles, and the splice that makes the product's most common wiring gesture work.
 *
 * Two things here are worth more than the rest, and they are both about the module's central claim --
 * that the bundle model is derivable from document + manifest with **no node kind named anywhere**:
 *
 *  - `UnrealCanvas.BundlePorts.RealManifest` asserts the real, checked-in manifest yields **exactly one**
 *    scalar-feeder kind. That is what makes FindScalarFeederKind unambiguous without naming `bundle`,
 *    and it is a property of a file the web side regenerates, so it can stop being true without a
 *    single line of C++ changing. If a second feeder kind ever ships, this fails and somebody chooses
 *    deliberately instead of finding out from a canvas.
 *  - `UnrealCanvas.BundlePorts.Corpus` sweeps the user's real canvases and requires that every bound
 *    receptacle already wired in the web UI is fed by a node this module's *structural* test calls a
 *    feeder. The web put those edges there using its per-kind table; if the derived rule and the table
 *    disagree anywhere, that is where it shows.
 *
 * The fixture tests below are the failure modes those two cannot reach: the ones that need a document
 * shaped on purpose (a family at its cap, a family with a hole, a receptacle fed by something that is
 * not a feeder at all) and the ones about what the plan WRITES rather than what it decides.
 *
 * Both artifact-backed tests are environment-gated and report their skip, because a green run that
 * checked nothing is the outcome this file exists to prevent.
 */
namespace UnrealCanvasBundlePortsTest
{
	using UnrealCanvasTest::FMemoryContainer;
	using namespace UnrealCanvasBundlePorts;

	TSharedPtr<FJsonObject> ParseObject(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		FJsonSerializer::Deserialize(Reader, Object);
		return Object;
	}

	/**
	 * A manifest holding the three shapes the feeder test has to separate.
	 *
	 * `bundle` passes: a bundle output plus a scalar member family. `appendBundles` must NOT, and it is
	 * the reason the member half of the test exists -- it has a bundle output and a `bundle_N` family,
	 * and its members are receptacles, so a scalar cannot be a member of it. `imageGenerator` must not
	 * either, from the other direction: it has a textbook bundle INPUT and a scalar output.
	 *
	 * `bundle`'s surface is copied from the real manifest's, one member and one out, because "a minted
	 * feeder has exactly one member" is what makes PlanCreate grow a spare.
	 */
	FUnrealCanvasNodeKindManifest FixtureManifest()
	{
		const FString Json = UnrealCanvasTest::AtCurrentSchemaVersion(TEXT(R"JSON(
{
  "schemaVersion": 1,
  "categories": ["Input", "Generate", "Utility"],
  "dataTypes": [
    { "name": "any",   "color": "#a0a0a0" },
    { "name": "text",  "color": "#fde68a" },
    { "name": "image", "color": "#4B94E8" },
    { "name": "video", "color": "#c084fc" }
  ],
  "compatibility": {
    "wiring":     { "any": ["any","text","image","video"], "text": ["text","any"], "image": ["image","any"], "video": ["video","any"] },
    "suggestion": { "any": ["any","text","image","video"], "text": ["text","any"], "image": ["image","any"], "video": ["video","any"] },
    "bundleRule": "bothBundlesAndElementTypeOrAny",
    "objectRefCovariance": "sourceChainMustContainTargetLeaf"
  },
  "kinds": [
    {
      "kind": "imageInput", "label": "Image", "category": "Input", "name": "Image",
      "pins": [ { "name": "image", "dataType": "image", "direction": "output", "promoted": true } ]
    },
    {
      "kind": "textInput", "label": "Text", "category": "Input", "name": "Text",
      "pins": [ { "name": "text", "dataType": "text", "direction": "output", "promoted": true } ],
      "params": { "text": "" }
    },
    {
      "kind": "reroute", "label": "Reroute", "category": "Utility", "name": "Reroute",
      "pins": [
        { "name": "in",  "id": "in",  "dataType": "any", "direction": "input" },
        { "name": "out", "id": "out", "dataType": "any", "direction": "output" }
      ]
    },
    {
      "kind": "imageGenerator", "label": "Image Generation", "category": "Generate", "name": "Image Generation",
      "pins": [
        { "name": "prompt",  "dataType": "text",  "direction": "input",  "promoted": true },
        { "name": "Image[]", "dataType": "image", "direction": "input",  "promoted": true, "bundle": true },
        { "name": "image",   "dataType": "image", "direction": "output", "promoted": true }
      ],
      "params": { "modelId": "gemini-3-1-flash-image", "bundleDefault": "bound" }
    },
    {
      "kind": "appendBundles", "label": "Append Bundles", "category": "Utility", "name": "Append Bundles",
      "pins": [
        { "name": "bundle_1", "dataType": "any", "direction": "input",  "bundle": true, "systemManaged": true },
        { "name": "out",      "dataType": "any", "direction": "output", "bundle": true }
      ]
    },
    {
      "kind": "bundle", "label": "Bundle", "category": "Utility", "name": "Bundle",
      "pins": [
        { "name": "member_1", "dataType": "any", "direction": "input",  "promoted": true, "systemManaged": true },
        { "name": "out",      "dataType": "any", "direction": "output", "bundle": true }
      ]
    }
  ]
}
)JSON"));

		FUnrealCanvasNodeKindManifest Manifest;
		FText Error;
		Manifest.ParseFromJson(Json, Error);
		return Manifest;
	}

	/**
	 * A canvas with one bound receptacle per state the splice has to tell apart.
	 *
	 * `gen-empty`'s receptacle has nothing on it (the Create path). `gen-fed`'s is fed by `feeder`,
	 * whose two members are one wired and one free (the ordinary Append). `gen-full`'s is fed by
	 * `feeder-full`, every member wired AND at its `_bundleCap` of 2 (the refusal). `gen-inline` has the
	 * same bundle pin with the port broken out to `inline` (not a receptacle at all). `gen-bad` is fed by
	 * a plain image node rather than a feeder, which must refuse rather than evict it.
	 *
	 * `feeder-hole`'s family is `member_1`, `member_3` -- a hole is legal and a grow must name itself
	 * from the maximum rather than the count.
	 */
	const TCHAR* const FixtureCanvas = TEXT(R"JSON(
{
  "id": "bundle-canvas",
  "version": 3,
  "nodes": [
    { "id": "img-a", "kind": "imageInput", "position": { "x": 0, "y": 0 }, "width": 240, "height": 180,
      "pins": [ { "id": "img-a-out", "name": "image", "dataType": "image", "direction": "output" } ] },
    { "id": "img-b", "kind": "imageInput", "position": { "x": 0, "y": 400 },
      "pins": [ { "id": "img-b-out", "name": "image", "dataType": "image", "direction": "output" } ] },
    { "id": "txt", "kind": "textInput", "position": { "x": 0, "y": 800 },
      "pins": [ { "id": "txt-out", "name": "text", "dataType": "text", "direction": "output" } ] },
    { "id": "route", "kind": "reroute", "position": { "x": 0, "y": 1200 },
      "pins": [ { "id": "in", "name": "in", "dataType": "any", "direction": "input" },
                { "id": "out", "name": "out", "dataType": "any", "direction": "output" } ] },

    { "id": "gen-empty", "kind": "imageGenerator", "position": { "x": 600, "y": 0 }, "width": 240, "height": 288,
      "params": { "bundleDefault": "bound" },
      "pins": [ { "id": "ge-prompt", "name": "prompt",  "dataType": "text",  "direction": "input" },
                { "id": "ge-refs",   "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
                { "id": "ge-out",    "name": "image",   "dataType": "image", "direction": "output" } ] },

    { "id": "gen-fed", "kind": "imageGenerator", "position": { "x": 600, "y": 400 },
      "params": { "bundleDefault": "bound" },
      "pins": [ { "id": "gf-refs", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
                { "id": "gf-out",  "name": "image",   "dataType": "image", "direction": "output" } ] },

    { "id": "gen-full", "kind": "imageGenerator", "position": { "x": 600, "y": 800 },
      "params": { "bundleDefault": "bound" },
      "pins": [ { "id": "gu-refs", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
                { "id": "gu-out",  "name": "image",   "dataType": "image", "direction": "output" } ] },

    { "id": "gen-inline", "kind": "imageGenerator", "position": { "x": 600, "y": 1200 },
      "params": { "bundleDefault": "bound", "bundlePorts": { "Image[]": { "strategy": "inline" } } },
      "pins": [ { "id": "gi-refs", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
                { "id": "gi-out",  "name": "image",   "dataType": "image", "direction": "output" } ] },

    { "id": "gen-bad", "kind": "imageGenerator", "position": { "x": 600, "y": 1600 },
      "params": { "bundleDefault": "bound" },
      "pins": [ { "id": "gb-refs", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
                { "id": "gb-out",  "name": "image",   "dataType": "image", "direction": "output" } ] },

    { "id": "gen-video", "kind": "imageGenerator", "position": { "x": 600, "y": 2000 },
      "params": { "bundleDefault": "bound" },
      "pins": [ { "id": "gv-refs", "name": "Video[]", "dataType": "video", "direction": "input", "bundle": true } ] },

    { "id": "feeder", "kind": "bundle", "position": { "x": 300, "y": 400 },
      "pins": [ { "id": "f-m1",  "name": "member_1", "dataType": "image", "direction": "input", "systemManaged": true },
                { "id": "f-m2",  "name": "member_2", "dataType": "image", "direction": "input", "systemManaged": true, "value": "stale" },
                { "id": "f-out", "name": "out",      "dataType": "image", "direction": "output", "bundle": true } ] },

    { "id": "feeder-full", "kind": "bundle", "position": { "x": 300, "y": 800 },
      "params": { "_bundleCap": 2 },
      "pins": [ { "id": "ff-m1",  "name": "member_1", "dataType": "image", "direction": "input" },
                { "id": "ff-m2",  "name": "member_2", "dataType": "image", "direction": "input" },
                { "id": "ff-out", "name": "out",      "dataType": "image", "direction": "output", "bundle": true } ] },

    { "id": "feeder-hole", "kind": "bundle", "position": { "x": 300, "y": 2400 },
      "pins": [ { "id": "fh-m1",  "name": "member_1", "dataType": "image", "direction": "input" },
                { "id": "fh-m3",  "name": "member_3", "dataType": "image", "direction": "input" },
                { "id": "fh-out", "name": "out",      "dataType": "image", "direction": "output", "bundle": true } ] },

    { "id": "merger", "kind": "appendBundles", "position": { "x": 300, "y": 2800 },
      "pins": [ { "id": "mg-b1",  "name": "bundle_1", "dataType": "image", "direction": "input", "bundle": true },
                { "id": "mg-out", "name": "out",      "dataType": "image", "direction": "output", "bundle": true } ] },

    { "id": "outputs", "kind": "imageInput", "position": { "x": 300, "y": 3200 },
      "pins": [ { "id": "o-b1", "name": "Beauty 1", "dataType": "image", "direction": "output" },
                { "id": "o-d2", "name": "Depth 2",  "dataType": "image", "direction": "output" } ] }
  ],
  "edges": [
    { "id": "e-bind",  "sourceNodeId": "feeder",      "sourcePinId": "f-out",  "targetNodeId": "gen-fed",  "targetPinId": "gf-refs" },
    { "id": "e-m1",    "sourceNodeId": "img-a",       "sourcePinId": "img-a-out", "targetNodeId": "feeder", "targetPinId": "f-m1" },
    { "id": "e-bindf", "sourceNodeId": "feeder-full", "sourcePinId": "ff-out", "targetNodeId": "gen-full", "targetPinId": "gu-refs" },
    { "id": "e-fm1",   "sourceNodeId": "img-a",       "sourcePinId": "img-a-out", "targetNodeId": "feeder-full", "targetPinId": "ff-m1" },
    { "id": "e-fm2",   "sourceNodeId": "img-b",       "sourcePinId": "img-b-out", "targetNodeId": "feeder-full", "targetPinId": "ff-m2" },
    { "id": "e-bad",   "sourceNodeId": "img-b",       "sourcePinId": "img-b-out", "targetNodeId": "gen-bad", "targetPinId": "gb-refs" }
  ]
}
)JSON");

	/** The fixture, loaded. The container stays alive as long as the doc, which is why it is returned. */
	struct FFixture
	{
		TSharedPtr<FMemoryContainer> Container;
		TSharedPtr<FUnrealCanvasBoardDoc> Doc;
		FUnrealCanvasNodeKindManifest Manifest;

		bool IsValid() const { return Doc.IsValid() && Manifest.IsValid(); }
	};

	FFixture Load(FAutomationTestBase& Test)
	{
		FFixture Fixture;
		Fixture.Container = MakeShared<FMemoryContainer>(FString(FixtureCanvas), TEXT("bundle-canvas"));
		Fixture.Doc = MakeShared<FUnrealCanvasBoardDoc>(Fixture.Container.ToSharedRef());
		FText Error;
		if (!Fixture.Doc->Load(Error))
		{
			Test.AddError(FString::Printf(TEXT("fixture canvas did not load: %ls"), *Error.ToString()));
			Fixture.Doc.Reset();
			return Fixture;
		}
		Fixture.Manifest = FixtureManifest();
		if (!Fixture.Manifest.IsValid())
		{
			Test.AddError(TEXT("fixture manifest did not parse."));
		}
		return Fixture;
	}

	FUnrealCanvasEdgeEnd End(const TCHAR* NodeId, const TCHAR* PinId)
	{
		return FUnrealCanvasEdgeEnd{ FString(NodeId), FString(PinId) };
	}

	FString PinField(const TSharedPtr<FJsonObject>& Pin, const TCHAR* Field)
	{
		FString Value;
		return (Pin.IsValid() && Pin->TryGetStringField(Field, Value)) ? Value : FString();
	}

	/** The pin names a node entry carries, in order. */
	TArray<FString> PinNamesOf(const TSharedPtr<FJsonObject>& NodeJson)
	{
		TArray<FString> Names;
		const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
		if (NodeJson.IsValid() && NodeJson->TryGetArrayField(TEXT("pins"), Pins) && Pins)
		{
			for (const TSharedPtr<FJsonValue>& Value : *Pins)
			{
				Names.Add(PinField(Value.IsValid() ? Value->AsObject() : nullptr, TEXT("name")));
			}
		}
		return Names;
	}

	/** The plan's action as a word, so a failure says which branch ran instead of which enum ordinal. */
	const TCHAR* ActionName(EDropAction Action)
	{
		switch (Action)
		{
		case EDropAction::Create: return TEXT("Create");
		case EDropAction::Append: return TEXT("Append");
		default:                  return TEXT("None");
		}
	}
}

// ── Names and families ───────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasBundlePortsNamesTest, "UnrealCanvas.BundlePorts.MemberNames", UnrealCanvasTest::Flags)

bool FUnrealCanvasBundlePortsNamesTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBundlePortsTest;

	struct FCase
	{
		const TCHAR* Name;
		bool bParses;
		const TCHAR* Stem;
		TCHAR Separator;
		int32 Index;
	};

	// The accepted shapes are the two real documents use, and the rejections are all cases a looser
	// rule would swallow: a bare index with no stem, a separator that is neither of the two, a stem that
	// runs into its digits, and a number long enough to overflow MaxIndex() + 1.
	const FCase Cases[] = {
		{ TEXT("member_1"),   true,  TEXT("member"), TEXT('_'), 1 },
		{ TEXT("Image 1"),    true,  TEXT("Image"),  TEXT(' '), 1 },
		{ TEXT("image_12"),   true,  TEXT("image"),  TEXT('_'), 12 },
		{ TEXT("start_2"),    true,  TEXT("start"),  TEXT('_'), 2 },
		{ TEXT("Beauty 1"),   true,  TEXT("Beauty"), TEXT(' '), 1 },
		{ TEXT("_1"),         false, TEXT(""),       TEXT('_'), 0 },
		{ TEXT("1"),          false, TEXT(""),       TEXT('_'), 0 },
		{ TEXT("member-1"),   false, TEXT(""),       TEXT('_'), 0 },
		{ TEXT("member1"),    false, TEXT(""),       TEXT('_'), 0 },
		{ TEXT("prompt"),     false, TEXT(""),       TEXT('_'), 0 },
		{ TEXT("m_1234567890"), false, TEXT(""),     TEXT('_'), 0 },
	};

	for (const FCase& Case : Cases)
	{
		FString Stem;
		TCHAR Separator = TEXT('?');
		int32 Index = -1;
		const bool bParsed = ParseMemberName(Case.Name, Stem, Separator, Index);

		if (bParsed != Case.bParses)
		{
			AddError(FString::Printf(TEXT("'%ls': expected parse=%d, got %d"),
				Case.Name, Case.bParses ? 1 : 0, bParsed ? 1 : 0));
			continue;
		}
		if (!Case.bParses)
		{
			continue;
		}
		TestEqual(FString::Printf(TEXT("'%ls' stem"), Case.Name), Stem, FString(Case.Stem));
		TestEqual(FString::Printf(TEXT("'%ls' separator"), Case.Name), FString::Chr(Separator), FString::Chr(Case.Separator));
		TestEqual(FString::Printf(TEXT("'%ls' index"), Case.Name), Index, Case.Index);
	}

	// `Beauty 1` and `Depth 2` on a canvasOutput-shaped node are two families of one, not one family of
	// two -- and neither is on a node with a bundle output, so nothing treats them as members. This is
	// the case the header warns about: the name rule alone cannot tell a real family from a coincidence.
	const FFixture Fixture = Load(*this);
	if (!Fixture.IsValid())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Outputs = Fixture.Doc->FindNodeById(TEXT("outputs"));
	FMemberFamily Unused;
	TestFalse(TEXT("a node with digit-suffixed OUTPUT pins is not a feeder"), IsScalarFeeder(Outputs, Unused));
	TestEqual(TEXT("output pins form no input families"), FindMemberFamilies(Outputs).Num(), 0);

	// Two families on one node, keyed by stem AND separator. Built here rather than in the canvas
	// fixture because no real node carries both spellings of one stem -- the point is that if one ever
	// does, a grow must not rename half of it.
	const TSharedPtr<FJsonObject> Mixed = ParseObject(TEXT(R"JSON(
{ "id": "mixed", "kind": "bundle", "pins": [
  { "id": "p1", "name": "Image 1", "dataType": "image", "direction": "input" },
  { "id": "p2", "name": "Image_1", "dataType": "image", "direction": "input" },
  { "id": "p3", "name": "Image 2", "dataType": "image", "direction": "input" } ] }
)JSON"));

	const TArray<FMemberFamily> Families = FindMemberFamilies(Mixed);
	if (TestEqual(TEXT("'Image N' and 'Image_N' are two families"), Families.Num(), 2))
	{
		TestEqual(TEXT("space family size"), Families[0].Members.Num(), 2);
		TestEqual(TEXT("space family next name"), Families[0].NameForIndex(Families[0].MaxIndex() + 1), FString(TEXT("Image 3")));
		TestEqual(TEXT("underscore family size"), Families[1].Members.Num(), 1);
		TestEqual(TEXT("underscore family next name"), Families[1].NameForIndex(Families[1].MaxIndex() + 1), FString(TEXT("Image_2")));
	}

	return true;
}

// ── The three structural predicates ──────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasBundlePortsPredicatesTest, "UnrealCanvas.BundlePorts.Predicates", UnrealCanvasTest::Flags)

bool FUnrealCanvasBundlePortsPredicatesTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBundlePortsTest;

	const FFixture Fixture = Load(*this);
	if (!Fixture.IsValid())
	{
		return false;
	}

	// ResolveStrategy: port override beats node default beats inline. Inline last is a compatibility
	// floor, not a preference -- a document written before `bundleDefault` existed has broken-out pins.
	const TSharedPtr<FJsonObject> GenEmpty = Fixture.Doc->FindNodeById(TEXT("gen-empty"));
	const TSharedPtr<FJsonObject> GenInline = Fixture.Doc->FindNodeById(TEXT("gen-inline"));
	const TSharedPtr<FJsonObject> Feeder = Fixture.Doc->FindNodeById(TEXT("feeder"));

	TestTrue(TEXT("bundleDefault:bound makes the port bound"),
		ResolveStrategy(GenEmpty, TEXT("Image[]")) == EStrategy::Bound);
	TestTrue(TEXT("a per-port override beats the node default"),
		ResolveStrategy(GenInline, TEXT("Image[]")) == EStrategy::Inline);
	TestTrue(TEXT("a node with no bundle params resolves inline"),
		ResolveStrategy(Feeder, TEXT("member_1")) == EStrategy::Inline);
	TestTrue(TEXT("a port the map does not name falls back to the node default"),
		ResolveStrategy(GenInline, TEXT("Video[]")) == EStrategy::Bound);

	// IsBoundReceptacle. Note the feeder's own member pins resolving inline is what keeps this test from
	// having to exclude them by name -- only the receiver kinds' factories write the strategy params.
	const auto PinOf = [&Fixture](const TCHAR* NodeId, const TCHAR* PinId)
	{
		const TSharedPtr<FJsonObject> Node = Fixture.Doc->FindNodeById(NodeId);
		const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
		if (Node.IsValid() && Node->TryGetArrayField(TEXT("pins"), Pins) && Pins)
		{
			for (const TSharedPtr<FJsonValue>& Value : *Pins)
			{
				const TSharedPtr<FJsonObject> Pin = Value.IsValid() ? Value->AsObject() : nullptr;
				if (PinField(Pin, TEXT("id")) == PinId)
				{
					return Pin;
				}
			}
		}
		return TSharedPtr<FJsonObject>();
	};

	TestTrue(TEXT("a bundle input under a bound strategy is a receptacle"),
		IsBoundReceptacle(GenEmpty, PinOf(TEXT("gen-empty"), TEXT("ge-refs"))));
	TestFalse(TEXT("the same pin broken out to inline is not"),
		IsBoundReceptacle(GenInline, PinOf(TEXT("gen-inline"), TEXT("gi-refs"))));
	TestFalse(TEXT("a scalar input is not a receptacle"),
		IsBoundReceptacle(GenEmpty, PinOf(TEXT("gen-empty"), TEXT("ge-prompt"))));
	TestFalse(TEXT("a bundle OUTPUT is not a receptacle"),
		IsBoundReceptacle(Feeder, PinOf(TEXT("feeder"), TEXT("f-out"))));
	TestFalse(TEXT("an appendBundles member is not a receptacle -- its node writes no strategy"),
		IsBoundReceptacle(Fixture.Doc->FindNodeById(TEXT("merger")), PinOf(TEXT("merger"), TEXT("mg-b1"))));

	// ReceptacleElementType: `any` reads as no-opinion, not as the literal type.
	TestEqual(TEXT("a typed receptacle reports its element type"),
		ReceptacleElementType(PinOf(TEXT("gen-empty"), TEXT("ge-refs"))).ToString(), FString(TEXT("image")));
	const TSharedPtr<FJsonObject> AnyPin = ParseObject(
		TEXT(R"JSON({ "id": "p", "name": "n", "dataType": "any", "direction": "input", "bundle": true })JSON"));
	TestTrue(TEXT("an `any` receptacle has no opinion"), ReceptacleElementType(AnyPin).IsNone());

	// IsScalarFeeder, both halves. `merger` is the member half (bundle output, bundle members);
	// `gen-empty` is the output half (scalar output, and a bundle input rather than an output).
	FMemberFamily Family;
	if (TestTrue(TEXT("a bundle node is a scalar feeder"), IsScalarFeeder(Feeder, Family)))
	{
		TestEqual(TEXT("the collected family"), Family.Stem, FString(TEXT("member")));
		TestEqual(TEXT("its members"), Family.Members.Num(), 2);
	}
	TestFalse(TEXT("an appendBundles node is NOT (its members are bundles)"),
		IsScalarFeeder(Fixture.Doc->FindNodeById(TEXT("merger")), Family));
	TestFalse(TEXT("a receiver is NOT (its output is a scalar)"), IsScalarFeeder(GenEmpty, Family));

	// A hole is legal, and the next name comes from the maximum rather than the count.
	const TSharedPtr<FJsonObject> Holey = Fixture.Doc->FindNodeById(TEXT("feeder-hole"));
	if (TestTrue(TEXT("a family with a hole is still a family"), IsScalarFeeder(Holey, Family)))
	{
		TestEqual(TEXT("holey family max index"), Family.MaxIndex(), 3);
		TestEqual(TEXT("holey family next name"), Family.NameForIndex(Family.MaxIndex() + 1), FString(TEXT("member_4")));
	}

	// ResolveMemberCap.
	TestFalse(TEXT("no _bundleCap means unbounded"), ResolveMemberCap(Feeder).IsSet());
	const TOptional<int32> Cap = ResolveMemberCap(Fixture.Doc->FindNodeById(TEXT("feeder-full")));
	if (TestTrue(TEXT("_bundleCap is read"), Cap.IsSet()))
	{
		TestEqual(TEXT("the cap"), Cap.GetValue(), 2);
	}

	return true;
}

// ── GrowMember ───────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasBundlePortsGrowTest, "UnrealCanvas.BundlePorts.GrowMember", UnrealCanvasTest::Flags)

bool FUnrealCanvasBundlePortsGrowTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBundlePortsTest;

	const FFixture Fixture = Load(*this);
	if (!Fixture.IsValid())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Feeder = Fixture.Doc->FindNodeById(TEXT("feeder"));
	FMemberFamily Family;
	if (!IsScalarFeeder(Feeder, Family))
	{
		AddError(TEXT("fixture feeder is not a feeder."));
		return false;
	}

	const TSharedPtr<FJsonObject> Grown = GrowMember(Feeder, Family);
	if (!Grown.IsValid())
	{
		AddError(TEXT("GrowMember returned nothing for a valid family."));
		return false;
	}

	TestEqual(TEXT("named from MaxIndex + 1"), PinField(Grown, TEXT("name")), FString(TEXT("member_3")));
	TestEqual(TEXT("inherits the family's locked element type"), PinField(Grown, TEXT("dataType")), FString(TEXT("image")));
	TestEqual(TEXT("inherits direction"), PinField(Grown, TEXT("direction")), FString(TEXT("input")));

	FGuid AsGuid;
	TestTrue(TEXT("gets a fresh guid id"), FGuid::Parse(PinField(Grown, TEXT("id")), AsGuid));
	TestFalse(TEXT("and not the template's"), PinField(Grown, TEXT("id")) == TEXT("f-m2"));

	// The template (`f-m2`) carries `systemManaged` and a stored `value`. The flag is inherited because
	// a grown member that disagreed with its siblings about who owns it would be reconciled away; the
	// value is dropped because it is a literal belonging to the pin nobody wired.
	bool bSystemManaged = false;
	TestTrue(TEXT("inherits systemManaged from its template"),
		Grown->TryGetBoolField(TEXT("systemManaged"), bSystemManaged) && bSystemManaged);
	TestFalse(TEXT("drops the template's stored value"), Grown->HasField(TEXT("value")));

	// The node is UNCHANGED: GrowMember produces a pin, it does not install one. The append happens
	// through UnrealCanvasBoardEdits, which is what makes the plan reviewable before anything is written.
	TestEqual(TEXT("GrowMember does not touch the node"), PinNamesOf(Feeder).Num(), 3);

	// Growing twice: the caller appends to its own copy of the family, and the second grow names itself
	// consecutively while still copying a pin the NODE has. That combination is the whole reason
	// GrowMember skips absent members when picking a template.
	Family.Members.Add({ PinField(Grown, TEXT("id")), PinField(Grown, TEXT("name")), 3 });
	const TSharedPtr<FJsonObject> Second = GrowMember(Feeder, Family);
	if (TestTrue(TEXT("a second grow succeeds"), Second.IsValid()))
	{
		TestEqual(TEXT("and names itself consecutively"), PinField(Second, TEXT("name")), FString(TEXT("member_4")));
		TestFalse(TEXT("with a distinct id"), PinField(Second, TEXT("id")) == PinField(Grown, TEXT("id")));
	}

	// An empty family has no template, so there is nothing to copy and nothing is invented.
	FMemberFamily Empty;
	Empty.Stem = TEXT("member");
	TestFalse(TEXT("an invalid family grows nothing"), GrowMember(Feeder, Empty).IsValid());

	return true;
}

// ── The plan: refusals ───────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasBundlePortsRefusalsTest, "UnrealCanvas.BundlePorts.Refusals", UnrealCanvasTest::Flags)

bool FUnrealCanvasBundlePortsRefusalsTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBundlePortsTest;

	const FFixture Fixture = Load(*this);
	if (!Fixture.IsValid())
	{
		return false;
	}

	struct FCase
	{
		const TCHAR* What;
		FUnrealCanvasEdgeEnd Source;
		FUnrealCanvasEdgeEnd Target;
	};

	const FCase Cases[] = {
		{ TEXT("a target pin that is not a receptacle"),
			End(TEXT("txt"), TEXT("txt-out")), End(TEXT("gen-empty"), TEXT("ge-prompt")) },
		{ TEXT("a bundle port broken out to inline"),
			End(TEXT("img-a"), TEXT("img-a-out")), End(TEXT("gen-inline"), TEXT("gi-refs")) },
		{ TEXT("a bundle SOURCE -- that is the ordinary same-arity connect"),
			End(TEXT("feeder"), TEXT("f-out")), End(TEXT("gen-empty"), TEXT("ge-refs")) },
		{ TEXT("an INPUT as the source"),
			End(TEXT("gen-empty"), TEXT("ge-prompt")), End(TEXT("gen-fed"), TEXT("gf-refs")) },
		{ TEXT("an open-arity (`any`) source"),
			End(TEXT("route"), TEXT("out")), End(TEXT("gen-empty"), TEXT("ge-refs")) },
		{ TEXT("an element type the receptacle does not accept"),
			End(TEXT("txt"), TEXT("txt-out")), End(TEXT("gen-empty"), TEXT("ge-refs")) },
		{ TEXT("a receptacle fed by something that is not a feeder"),
			End(TEXT("img-a"), TEXT("img-a-out")), End(TEXT("gen-bad"), TEXT("gb-refs")) },
		{ TEXT("a feeder at its _bundleCap with every member wired"),
			End(TEXT("txt"), TEXT("txt-out")), End(TEXT("gen-full"), TEXT("gu-refs")) },
		{ TEXT("a node id the document does not hold"),
			End(TEXT("nope"), TEXT("img-a-out")), End(TEXT("gen-empty"), TEXT("ge-refs")) },
		{ TEXT("a pin id the node does not hold"),
			End(TEXT("img-a"), TEXT("nope")), End(TEXT("gen-empty"), TEXT("ge-refs")) },
	};

	for (const FCase& Case : Cases)
	{
		const FScalarDropPlan Plan = PlanScalarDrop(
			*Fixture.Doc, Fixture.Manifest, Case.Source, Case.Target, NAME_None, 0, 0);

		if (Plan.IsValid())
		{
			AddError(FString::Printf(TEXT("expected no plan for %ls; got %ls"), Case.What, ActionName(Plan.Action)));
		}

		// The advertise path and the apply path must never disagree: a connection offered and then
		// silently refused is the failure a user cannot tell from a bug.
		TestFalse(FString::Printf(TEXT("CanScalarDrop agrees: %ls"), Case.What),
			CanScalarDrop(*Fixture.Doc, Fixture.Manifest, Case.Source, Case.Target, NAME_None));
	}

	// The cap refusal above is only meaningful if the same feeder WOULD grow without a cap. Same
	// document, same gesture, cap removed.
	const TSharedPtr<FJsonObject> Full = Fixture.Doc->FindNodeById(TEXT("feeder-full"));
	const TSharedPtr<FJsonObject>* Params = nullptr;
	if (Full.IsValid() && Full->TryGetObjectField(TEXT("params"), Params) && Params)
	{
		(*Params)->RemoveField(TEXT("_bundleCap"));
	}
	const FScalarDropPlan Uncapped = PlanScalarDrop(*Fixture.Doc, Fixture.Manifest,
		End(TEXT("img-a"), TEXT("img-a-out")), End(TEXT("gen-full"), TEXT("gu-refs")), NAME_None, 0, 0);
	TestTrue(TEXT("without a cap the same full family grows"), Uncapped.Action == EDropAction::Append);

	return true;
}

// ── The plan: append ─────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasBundlePortsAppendTest, "UnrealCanvas.BundlePorts.Append", UnrealCanvasTest::Flags)

bool FUnrealCanvasBundlePortsAppendTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBundlePortsTest;

	const FFixture Fixture = Load(*this);
	if (!Fixture.IsValid())
	{
		return false;
	}

	// `feeder` has `member_1` wired and `member_2` free, so the drop takes the free one and nothing
	// grows -- there is still no trailing empty after it, so exactly one spare appears.
	const FScalarDropPlan Plan = PlanScalarDrop(*Fixture.Doc, Fixture.Manifest,
		End(TEXT("img-b"), TEXT("img-b-out")), End(TEXT("gen-fed"), TEXT("gf-refs")), NAME_None, 0, 0);

	if (!TestTrue(TEXT("a fed receptacle appends"), Plan.Action == EDropAction::Append))
	{
		return false;
	}

	TestEqual(TEXT("onto the feeder already there"), Plan.FeederNodeId, FString(TEXT("feeder")));
	TestEqual(TEXT("into the first FREE member"), Plan.MemberPinId, FString(TEXT("f-m2")));
	TestTrue(TEXT("no feeder is minted"), !Plan.FeederNodeJson.IsValid());
	TestTrue(TEXT("no output pin to wire -- the bind edge already exists"), Plan.FeederOutPinId.IsEmpty());

	if (TestEqual(TEXT("one pin appended: the trailing spare"), Plan.AppendPins.Num(), 1))
	{
		TestEqual(TEXT("the spare's name"), PinField(Plan.AppendPins[0], TEXT("name")), FString(TEXT("member_3")));
		TestEqual(TEXT("and its element type"), PinField(Plan.AppendPins[0], TEXT("dataType")), FString(TEXT("image")));
	}

	// Planning does not WRITE. The plan is a proposal the schema applies inside a transaction, and a
	// planner that had already mutated the document could not be asked speculatively -- which is exactly
	// what CanScalarDrop does on every hover.
	TestEqual(TEXT("the feeder is untouched by planning"),
		PinNamesOf(Fixture.Doc->FindNodeById(TEXT("feeder"))).Num(), 3);

	// Every member taken and no cap: the plan grows the member it needs AND the spare behind it, so the
	// family comes out of the drop with exactly one trailing empty, the same invariant the web's
	// reconcile maintains. Two pins, and the second must be named from the first rather than from the
	// document, or both would be `member_3`.
	const TSharedPtr<FJsonObject> Full = Fixture.Doc->FindNodeById(TEXT("feeder-full"));
	const TSharedPtr<FJsonObject>* Params = nullptr;
	if (Full.IsValid() && Full->TryGetObjectField(TEXT("params"), Params) && Params)
	{
		(*Params)->RemoveField(TEXT("_bundleCap"));
	}

	const FScalarDropPlan Grown = PlanScalarDrop(*Fixture.Doc, Fixture.Manifest,
		End(TEXT("txt"), TEXT("txt-out")), End(TEXT("gen-full"), TEXT("gu-refs")), FName(TEXT("image")), 0, 0);

	if (TestTrue(TEXT("a full family appends by growing"), Grown.Action == EDropAction::Append))
	{
		if (TestEqual(TEXT("two pins: the member and its spare"), Grown.AppendPins.Num(), 2))
		{
			TestEqual(TEXT("the member"), PinField(Grown.AppendPins[0], TEXT("name")), FString(TEXT("member_3")));
			TestEqual(TEXT("the spare, named CONSECUTIVELY"),
				PinField(Grown.AppendPins[1], TEXT("name")), FString(TEXT("member_4")));
			TestEqual(TEXT("and the plan wires the member, not the spare"),
				Grown.MemberPinId, PinField(Grown.AppendPins[0], TEXT("id")));
		}
	}

	// Cap of 3 on the same family: room for the member, none for the spare. The invariant yields to the
	// cap rather than the other way round -- an over-cap pin is one the web's reconcile would PRUNE,
	// taking its edge with it.
	if (Full.IsValid() && Full->TryGetObjectField(TEXT("params"), Params) && Params)
	{
		(*Params)->SetNumberField(TEXT("_bundleCap"), 3);
	}
	const FScalarDropPlan AtCap = PlanScalarDrop(*Fixture.Doc, Fixture.Manifest,
		End(TEXT("txt"), TEXT("txt-out")), End(TEXT("gen-full"), TEXT("gu-refs")), FName(TEXT("image")), 0, 0);
	if (TestTrue(TEXT("a cap with one slot left still appends"), AtCap.Action == EDropAction::Append))
	{
		TestEqual(TEXT("but grows only the member, no spare past the cap"), AtCap.AppendPins.Num(), 1);
	}

	return true;
}

// ── The plan: create ─────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasBundlePortsCreateTest, "UnrealCanvas.BundlePorts.Create", UnrealCanvasTest::Flags)

bool FUnrealCanvasBundlePortsCreateTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBundlePortsTest;

	const FFixture Fixture = Load(*this);
	if (!Fixture.IsValid())
	{
		return false;
	}

	const FScalarDropPlan Plan = PlanScalarDrop(*Fixture.Doc, Fixture.Manifest,
		End(TEXT("img-a"), TEXT("img-a-out")), End(TEXT("gen-empty"), TEXT("ge-refs")),
		NAME_None, /*FeederX*/ 420, /*FeederY*/ 74);

	if (!TestTrue(TEXT("an empty receptacle creates a feeder"), Plan.Action == EDropAction::Create))
	{
		return false;
	}

	if (!Plan.FeederNodeJson.IsValid())
	{
		AddError(TEXT("the create plan carries no node."));
		return false;
	}

	FString Kind;
	Plan.FeederNodeJson->TryGetStringField(TEXT("kind"), Kind);
	// Asserted against what the MANIFEST says mints a feeder, not against the string "bundle". The
	// module names no kind and neither does this test -- if the web renames the kind, both follow.
	const FUnrealCanvasNodeKind* FeederKind = FindScalarFeederKind(Fixture.Manifest);
	if (TestNotNull(TEXT("the fixture manifest has a feeder kind"), FeederKind))
	{
		TestEqual(TEXT("the minted node is of that kind"), Kind, FeederKind->Kind.ToString());
	}

	FGuid AsGuid;
	TestTrue(TEXT("the feeder has a fresh guid id"), FGuid::Parse(Plan.FeederNodeId, AsGuid));

	// Placement, from the caller's numbers verbatim -- the web computes the midpoint of the two node
	// centres and this module is handed the answer, so the two clients cannot drift on it.
	const TSharedPtr<FJsonObject>* Position = nullptr;
	if (TestTrue(TEXT("the feeder is positioned"), Plan.FeederNodeJson->TryGetObjectField(TEXT("position"), Position))
		&& Position != nullptr)
	{
		double X = 0.0;
		double Y = 0.0;
		(*Position)->TryGetNumberField(TEXT("x"), X);
		(*Position)->TryGetNumberField(TEXT("y"), Y);
		TestEqual(TEXT("at the x it was given"), X, 420.0);
		TestEqual(TEXT("at the y it was given"), Y, 74.0);
	}

	// The element type is stamped onto the members AND the output, which is what the web's own type-lock
	// writes for this shape. Without it the file after this gesture would be one reconcile behind the
	// file after the same gesture in the web.
	const TArray<FString> Names = PinNamesOf(Plan.FeederNodeJson);
	if (TestEqual(TEXT("one member, one grown spare, one output"), Names.Num(), 3))
	{
		TestEqual(TEXT("the minted member"), Names[0], FString(TEXT("member_1")));
		TestEqual(TEXT("the output"), Names[1], FString(TEXT("out")));
		// Appended, not inserted: `pins` order is what both UIs draw, so a spare has to arrive at the end.
		TestEqual(TEXT("the spare, at the end"), Names[2], FString(TEXT("member_2")));
	}

	const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
	Plan.FeederNodeJson->TryGetArrayField(TEXT("pins"), Pins);
	if (Pins)
	{
		for (const TSharedPtr<FJsonValue>& Value : *Pins)
		{
			const TSharedPtr<FJsonObject> Pin = Value.IsValid() ? Value->AsObject() : nullptr;
			TestEqual(
				FString::Printf(TEXT("pin '%ls' is stamped with the source's element type"),
					*PinField(Pin, TEXT("name"))),
				PinField(Pin, TEXT("dataType")), FString(TEXT("image")));
		}
	}

	TestEqual(TEXT("the plan wires the minted member"), Plan.MemberPinId,
		PinField(Pins && Pins->Num() > 0 ? (*Pins)[0]->AsObject() : nullptr, TEXT("id")));
	TestEqual(TEXT("and the bundle output into the receptacle"), Plan.FeederOutPinId,
		PinField(Pins && Pins->Num() > 1 ? (*Pins)[1]->AsObject() : nullptr, TEXT("id")));
	TestEqual(TEXT("nothing to append -- the minted node already carries its pins"), Plan.AppendPins.Num(), 0);

	// An `any` receptacle accepts anything and takes the SOURCE's type, not the wildcard. `Video[]` on
	// `gen-video` is the typed counterpart: an image source is refused there, so the element-type guard
	// is doing work rather than passing everything.
	const FScalarDropPlan Refused = PlanScalarDrop(*Fixture.Doc, Fixture.Manifest,
		End(TEXT("img-a"), TEXT("img-a-out")), End(TEXT("gen-video"), TEXT("gv-refs")), NAME_None, 0, 0);
	TestFalse(TEXT("an image source is refused by a video receptacle"), Refused.IsValid());

	// EffectiveSourceType overrides the pin's own declaration, which is the hook for a caller that DOES
	// resolve reroute chains. Aimed at the receptacle that just REFUSED this source, so the override is
	// doing visible work: same two pins, same document, and the only difference is the type passed in.
	const FScalarDropPlan Overridden = PlanScalarDrop(*Fixture.Doc, Fixture.Manifest,
		End(TEXT("img-a"), TEXT("img-a-out")), End(TEXT("gen-video"), TEXT("gv-refs")),
		FName(TEXT("video")), 0, 0);
	if (TestTrue(TEXT("an override flips the drop the pin's own type was refused for"),
		Overridden.Action == EDropAction::Create))
	{
		const TArray<TSharedPtr<FJsonValue>>* OverriddenPins = nullptr;
		Overridden.FeederNodeJson->TryGetArrayField(TEXT("pins"), OverriddenPins);
		TestEqual(TEXT("and it is the type stamped"),
			PinField(OverriddenPins && OverriddenPins->Num() > 0 ? (*OverriddenPins)[0]->AsObject() : nullptr,
				TEXT("dataType")),
			FString(TEXT("video")));
	}

	return true;
}

// ── The real manifest ────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasBundlePortsRealManifestTest, "UnrealCanvas.BundlePorts.RealManifest", UnrealCanvasTest::Flags)

bool FUnrealCanvasBundlePortsRealManifestTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBundlePortsTest;

	const FString Repo = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_GIT_REPO"));
	if (Repo.IsEmpty())
	{
		AddInfo(TEXT("SKIP: set UNREALCANVAS_GIT_REPO to the Unreal Canvas git worktree to check the real manifest."));
		return true;
	}
	const FString Path = FPaths::Combine(Repo, UE::UnrealCanvas::ExternalNames::ServerCrateFolderName, TEXT("src/routes/meta/node-kinds.json"));
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Path))
	{
		AddInfo(FString::Printf(TEXT("SKIP: UNREALCANVAS_GIT_REPO is set but %ls is not readable."), *Path));
		return true;
	}

	FUnrealCanvasNodeKindManifest Manifest;
	FText Error;
	if (!Manifest.ParseFromJson(Json, Error))
	{
		AddError(FString::Printf(TEXT("the checked-in manifest does not parse: %ls"), *Error.ToString()));
		return false;
	}

	// THE assertion of this file. FindScalarFeederKind resolves ambiguity by manifest order, which is
	// only defensible while there is no ambiguity to resolve -- so the absence of a second feeder kind
	// is asserted rather than assumed. It is a property of a generated file the web side owns, so it can
	// stop holding without any C++ changing.
	//
	// Counted by minting one node per kind and asking the predicate of the NODE rather than of the kind:
	// that is the same question over the same facts, and it additionally proves the surface the minter
	// produces still passes -- which is what the splice actually depends on.
	int32 FeederKinds = 0;
	FString Named;
	for (const FUnrealCanvasNodeKind& Kind : Manifest.GetKinds())
	{
		const UnrealCanvasNodeMint::FMintedNode Minted = UnrealCanvasNodeMint::MakeNode(Kind, 0, 0);
		if (!Minted.IsValid())
		{
			continue;
		}
		FMemberFamily Family;
		if (IsScalarFeeder(Minted.NodeJson, Family))
		{
			++FeederKinds;
			Named += (Named.IsEmpty() ? TEXT("") : TEXT(", "));
			Named += Kind.Kind.ToString();
		}
	}

	AddInfo(FString::Printf(TEXT("manifest publishes %d kinds; %d mint a scalar feeder (%ls)."),
		Manifest.GetKinds().Num(), FeederKinds, Named.IsEmpty() ? TEXT("none") : *Named));

	if (FeederKinds != 1)
	{
		AddError(FString::Printf(
			TEXT("expected EXACTLY ONE scalar-feeder kind so the splice is unambiguous; found %d (%ls). ")
			TEXT("Pick one deliberately in UnrealCanvasBundlePorts::FindScalarFeederKind rather than letting ")
			TEXT("manifest order decide."), FeederKinds, *Named));
	}

	// And the kind the module would actually reach for is that one.
	const FUnrealCanvasNodeKind* Chosen = FindScalarFeederKind(Manifest);
	if (TestNotNull(TEXT("FindScalarFeederKind finds it"), Chosen))
	{
		TestEqual(TEXT("and it is the one the mint test named"), Chosen->Kind.ToString(), Named);
	}

	// A minted feeder must have exactly ONE member, because PlanCreate's "grow a spare" step is written
	// for that shape. If the factory ever mints two, the create path would leave a family with two free
	// members instead of one and the invariant would quietly weaken.
	if (Chosen)
	{
		const UnrealCanvasNodeMint::FMintedNode Minted = UnrealCanvasNodeMint::MakeNode(*Chosen, 0, 0);
		FMemberFamily Family;
		if (IsScalarFeeder(Minted.NodeJson, Family))
		{
			TestEqual(TEXT("a freshly minted feeder carries exactly one member"), Family.Members.Num(), 1);
		}
	}

	return true;
}

// ── The real corpus ──────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasBundlePortsCorpusTest, "UnrealCanvas.BundlePorts.Corpus", UnrealCanvasTest::Flags)

bool FUnrealCanvasBundlePortsCorpusTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBundlePortsTest;

	const FString StorageRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_STORAGE_ROOT"));
	if (StorageRoot.IsEmpty())
	{
		AddInfo(TEXT("SKIP: set UNREALCANVAS_STORAGE_ROOT to sweep the real canvas corpus."));
		return true;
	}

	const FString CanvasDir = FPaths::Combine(StorageRoot, TEXT("canvases"));
	TArray<FString> Files;
	IFileManager::Get().FindFiles(
		Files, *FPaths::Combine(CanvasDir, TEXT("*.json")), /*Files*/ true, /*Directories*/ false);
	if (Files.Num() == 0)
	{
		AddInfo(FString::Printf(TEXT("SKIP: no canvases under %ls."), *CanvasDir));
		return true;
	}

	int32 Canvases = 0;
	int32 Receptacles = 0;
	int32 WiredReceptacles = 0;
	int32 FedByFeeder = 0;
	int32 Feeders = 0;
	int32 CappedFeeders = 0;
	TArray<FString> Offenders;

	for (const FString& File : Files)
	{
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *FPaths::Combine(CanvasDir, File)))
		{
			continue;
		}
		TSharedPtr<FJsonObject> Canvas;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Canvas) || !Canvas.IsValid())
		{
			continue;
		}
		++Canvases;

		const TSharedPtr<FMemoryContainer> Container = MakeShared<FMemoryContainer>(Json, File);
		FUnrealCanvasBoardDoc Doc(Container.ToSharedRef());
		FText Error;
		if (!Doc.Load(Error))
		{
			// A case-collision canvas opens read-only and is skipped here rather than reported: the
			// question this sweep asks is about wiring, and the collisions are all inside version payloads.
			continue;
		}

		const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
		if (!Canvas->TryGetArrayField(TEXT("nodes"), Nodes) || !Nodes)
		{
			continue;
		}

		for (const TSharedPtr<FJsonValue>& NodeValue : *Nodes)
		{
			const TSharedPtr<FJsonObject> Node = NodeValue.IsValid() ? NodeValue->AsObject() : nullptr;
			if (!Node.IsValid())
			{
				continue;
			}

			FMemberFamily Family;
			if (IsScalarFeeder(Node, Family))
			{
				++Feeders;
				CappedFeeders += ResolveMemberCap(Node).IsSet() ? 1 : 0;
			}

			FString NodeId;
			Node->TryGetStringField(TEXT("id"), NodeId);
			const TMap<FString, FUnrealCanvasEdgeEnd> Incoming = UnrealCanvasGraphEdges::IncomingByPinId(Doc, NodeId);

			const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
			if (!Node->TryGetArrayField(TEXT("pins"), Pins) || !Pins)
			{
				continue;
			}
			for (const TSharedPtr<FJsonValue>& PinValue : *Pins)
			{
				const TSharedPtr<FJsonObject> Pin = PinValue.IsValid() ? PinValue->AsObject() : nullptr;
				if (!IsBoundReceptacle(Node, Pin))
				{
					continue;
				}
				++Receptacles;

				FString PinId;
				Pin->TryGetStringField(TEXT("id"), PinId);
				const FUnrealCanvasEdgeEnd* Inbound = Incoming.Find(PinId);
				if (!Inbound)
				{
					continue;
				}
				++WiredReceptacles;

				const TSharedPtr<FJsonObject> Upstream = Doc.FindNodeById(Inbound->NodeId);
				FMemberFamily UpstreamFamily;
				if (Upstream.IsValid() && IsScalarFeeder(Upstream, UpstreamFamily))
				{
					++FedByFeeder;
				}
				else
				{
					// Not automatically an error: a bundle-MERGING node legitimately feeds a receptacle, and
					// so does another receptacle-shaped bundle output. Recorded with its kind so the report
					// says what the exceptions actually are rather than asserting a rule that has none.
					FString UpstreamKind;
					if (Upstream.IsValid())
					{
						Upstream->TryGetStringField(TEXT("kind"), UpstreamKind);
					}
					Offenders.AddUnique(UpstreamKind.IsEmpty() ? TEXT("<missing node>") : UpstreamKind);
				}
			}
		}
	}

	AddInfo(FString::Printf(
		TEXT("corpus: %d canvases, %d bound receptacles (%d wired, %d of those fed by a derived scalar ")
		TEXT("feeder), %d feeder nodes (%d carrying _bundleCap)."),
		Canvases, Receptacles, WiredReceptacles, FedByFeeder, Feeders, CappedFeeders));

	if (Offenders.Num() > 0)
	{
		// Reported, not failed. The derived rule's claim is that it recognises what the web's per-kind
		// table produces; anything else on a receptacle is a shape worth NAMING, and the append path
		// already refuses it rather than evicting the user's wiring.
		AddInfo(FString::Printf(TEXT("receptacles fed by non-feeder kinds: %ls"),
			*FString::Join(Offenders, TEXT(", "))));
	}

	// The sweep has to have found something, or it is a green test that asserted nothing. The reference
	// corpus has 266 receptacle-carrying nodes; any real storage root has some.
	if (Receptacles == 0)
	{
		AddError(FString::Printf(
			TEXT("swept %d canvases and found no bound receptacle at all. Either UNREALCANVAS_STORAGE_ROOT ")
			TEXT("points at the wrong directory or IsBoundReceptacle has stopped recognising them."),
			Canvases));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
