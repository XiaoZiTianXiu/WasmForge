// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSchemaPins.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasServiceRegistry.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * What a model change does to a node's input pins.
 *
 * This is the half of "select a model and the pins update" that no amount of clicking the picker
 * proves, because every interesting case is one the demo canvas does not happen to contain: a
 * provider that spells `start_frame` as `startImage`, a family that must stay inline however the
 * node is configured, a pin whose gate closed when the mode did, a receptacle shadowing the inline
 * members that already carry the user's wires. Each of those produces a node that LOOKS right and
 * dispatches wrong, so each gets a test naming the exact pin surface it should end with.
 *
 * The assertions are one string per plan -- `add:` / `remove:` / `strand:` in document order --
 * rather than N counts. A count tells you a plan was wrong; the string tells you how, and it is the
 * difference between a failure you can read and one you have to re-derive.
 *
 * Everything here is headless: a registry parsed from a literal payload and a node parsed from a
 * literal document. No editor, no EdGraph, no server -- which is the point of UnrealCanvasSchemaPins
 * living in UnrealCanvasClient rather than beside the widget that hosts the dropdown.
 */
namespace UnrealCanvasSchemaPinsTest
{
	/**
	 * Four schemas covering the shapes a real switch runs through.
	 *
	 * `svc-old` and `svc-new` are the user's case in miniature -- the same two conditioning inputs
	 * under different provider ids, plus inputs only the newer one declares. The ids differ on
	 * purpose (`startImage` vs `start_frame`): a switch between them must NOT add a second start-frame
	 * pin, and the only thing that stops it is the semantic claim.
	 *
	 * `svc-new`'s `keyframe` family carries `perSlotIndex`, so it is inline-only whatever the node's
	 * bundle strategy says; `svc-bundle`'s `images` family does not, so it is the one that can become
	 * a receptacle. Having both means the strategy rule and the perSlotIndex override can be told
	 * apart, which a single family would not allow.
	 *
	 * `svc-contested` exists for PinNameForSpec alone: two pins claiming one semantic at one dataType.
	 */
	const TCHAR* const RegistryPayload = TEXT(R"JSON(
{
  "services": {
    "svc-old": {
      "label": "Old Video",
      "category": "video-generator",
      "provider": "test",
      "auth": "test-auth",
      "pins": [
        { "id": "startImage", "dataType": "image", "semantic": "start_frame" },
        { "id": "endImage",   "dataType": "image", "semantic": "end_frame" }
      ]
    },
    "svc-new": {
      "label": "New Video",
      "category": "video-generator",
      "provider": "test",
      "auth": "test-auth",
      "pins": [
        { "id": "start_frame",  "dataType": "image", "semantic": "start_frame" },
        { "id": "source_video", "dataType": "video", "semantic": "source" },
        { "id": "mask",         "dataType": "image", "semantic": "mask",
          "visibleIf": { "paramEquals": { "key": "mode", "value": "edit" } } },
        { "id": "keyframe", "dataType": "image",
          "variadic": { "min": 0, "max": 4, "defaultCount": 2, "perSlotIndex": "frame" } },
        { "id": "extra", "dataType": "image",
          "variadic": { "min": 0, "max": 3, "defaultCount": 1 },
          "visibleIf": { "paramEquals": { "key": "mode", "value": "edit" } } }
      ]
    },
    "svc-bundle": {
      "label": "Bundle Image",
      "category": "image-generator",
      "provider": "test",
      "auth": "test-auth",
      "pins": [
        { "id": "images", "dataType": "image",
          "variadic": { "min": 0, "max": 8, "defaultCount": 2 } }
      ]
    },
    "svc-capped": {
      "label": "Capped",
      "category": "video-generator",
      "provider": "test",
      "auth": "test-auth",
      "pins": [
        { "id": "keyframe", "dataType": "image",
          "variadic": {
            "min": 0, "max": 4, "defaultCount": 2, "perSlotIndex": "frame",
            "maxWhen": [
              { "max": 0,
                "predicate": { "not": { "paramEquals": { "key": "mode", "value": "edit" } } } }
            ]
          } }
      ]
    },
    "svc-contested": {
      "label": "Contested",
      "category": "image-generator",
      "provider": "test",
      "auth": "test-auth",
      "pins": [
        { "id": "refA", "dataType": "image", "semantic": "reference" },
        { "id": "refB", "dataType": "image", "semantic": "reference" },
        { "id": "refVideo", "dataType": "video", "semantic": "reference" },
        { "id": "soleMask", "dataType": "image", "semantic": "mask" }
      ]
    }
  }
}
)JSON");

	/** The registry, parsed once per test. Null (with the failure reported) if the payload is broken. */
	TSharedPtr<FUnrealCanvasServiceRegistry> LoadRegistry(FAutomationTestBase& Test)
	{
		const TSharedRef<FUnrealCanvasServiceRegistry> Registry = MakeShared<FUnrealCanvasServiceRegistry>();
		FText Error;
		if (!Registry->ParseFromJson(RegistryPayload, Error))
		{
			Test.AddError(FString::Printf(TEXT("fixture registry did not parse: %s"), *Error.ToString()));
			return nullptr;
		}
		return Registry;
	}

	TSharedPtr<FJsonObject> ParseNode(FAutomationTestBase& Test, const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
		{
			Test.AddError(TEXT("fixture node did not parse"));
			return nullptr;
		}
		return Object;
	}

	/**
	 * One plan as one comparable line.
	 *
	 * Adds carry their dataType because a pin of the right name and the wrong type is a wire the user
	 * cannot make and a failure the name alone would hide. Removes and strands carry ids, since that is
	 * what they are -- and an id in the wrong list is the whole difference between "kept the user's
	 * wiring" and "silently cut it".
	 */
	FString Describe(const UnrealCanvasSchemaPins::FPlan& Plan)
	{
		TArray<FString> Parts;
		for (const FUnrealCanvasManifestPin& Add : Plan.Adds)
		{
			Parts.Add(FString::Printf(TEXT("add:%s(%s)%s"),
				*Add.Name, *Add.DataType.ToString(), Add.bBundle ? TEXT("[bundle]") : TEXT("")));
		}
		for (const FString& Id : Plan.RemoveIds)
		{
			Parts.Add(FString::Printf(TEXT("remove:%s"), *Id));
		}
		for (const FString& Id : Plan.StrandedIds)
		{
			Parts.Add(FString::Printf(TEXT("strand:%s"), *Id));
		}
		return Parts.Num() > 0 ? FString::Join(Parts, TEXT(" ")) : TEXT("<empty>");
	}

	/**
	 * Every minted pin is promoted, system-managed and UNLABELLED.
	 *
	 * Checked on every plan rather than once, because the three travel together and the consequence of
	 * losing one is invisible until much later: an unpromoted pin is reachable only from the details
	 * panel, and a pin that is not system-managed can never be removed by the NEXT model change, so a
	 * node accumulates its whole switching history. The empty label is the deliberate deviation the
	 * header explains -- writing the schema's label here would put a different string in the document
	 * than the web puts there.
	 */
	void ExpectMintShape(FAutomationTestBase& Test, const TCHAR* Label, const UnrealCanvasSchemaPins::FPlan& Plan)
	{
		for (const FUnrealCanvasManifestPin& Add : Plan.Adds)
		{
			if (!Add.bPromoted || !Add.bSystemManaged || !Add.Label.IsEmpty())
			{
				Test.AddError(FString::Printf(
					TEXT("%s: minted pin '%s' has the wrong shape (promoted=%d systemManaged=%d label='%s')"),
					Label, *Add.Name, Add.bPromoted ? 1 : 0, Add.bSystemManaged ? 1 : 0, *Add.Label));
			}
		}
	}
}

/**
 * The user's case: switch a video generator from one provider to another and the conditioning pins
 * follow -- including the one whose id changed but whose MEANING did not.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasSchemaPinsSwitchTest, "UnrealCanvas.SchemaPins.Switch", UnrealCanvasTest::Flags)

bool FUnrealCanvasSchemaPinsSwitchTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasSchemaPinsTest;

	const TSharedPtr<FUnrealCanvasServiceRegistry> Registry = LoadRegistry(*this);
	if (!Registry.IsValid())
	{
		return false;
	}

	// A node as `svc-old` left it: the two pins that schema declares, under the names the semantic
	// claim gave them rather than under the provider's own ids.
	const TSharedPtr<FJsonObject> Node = ParseNode(*this, TEXT(R"JSON(
{
  "id": "n1", "kind": "videoGenerator",
  "params": { "model": "svc-new" },
  "pins": [
    { "id": "p-start", "name": "start_frame", "dataType": "image", "systemManaged": true },
    { "id": "p-end",   "name": "end_frame",   "dataType": "image", "systemManaged": true },
    { "id": "p-out",   "name": "video", "dataType": "video", "direction": "output" }
  ]
}
)JSON"));
	if (!Node.IsValid())
	{
		return false;
	}

	const UnrealCanvasSchemaPins::FPlan Plan =
		UnrealCanvasSchemaPins::PlanForSchema(Node, Registry->FindService(TEXT("svc-new")), TSet<FString>());

	// `start_frame` is NOT re-added even though the new schema spells its id differently, `source` is
	// the semantic name of `source_video`, the keyframe family opens its two declared slots inline,
	// `mask` and `extra` stay away because the mode gate is closed, and `end_frame` -- which the new
	// model does not declare and nothing is wired into -- goes.
	TestEqual(TEXT("plan"), Describe(Plan),
		TEXT("add:source(video) add:keyframe_1(image) add:keyframe_2(image) remove:p-end"));
	ExpectMintShape(*this, TEXT("switch"), Plan);

	// The output pin is not a plan's business at all. Asserted separately because it is the kind of
	// thing a loosened input filter would break without changing any add or remove above.
	TestFalse(TEXT("output pin untouched"), Plan.RemoveIds.Contains(TEXT("p-out")));

	// Switching BACK, from the node the plan above would have produced -- which has to be spelled out
	// rather than re-planned against the same document, because the interesting asymmetry only exists
	// once the first switch has been applied. `svc-old` declares neither `source` nor a keyframe family,
	// so both go, and `end_frame` returns.
	const TSharedPtr<FJsonObject> Switched = ParseNode(*this, TEXT(R"JSON(
{
  "id": "n1", "kind": "videoGenerator",
  "params": { "model": "svc-old" },
  "pins": [
    { "id": "p-start", "name": "start_frame", "dataType": "image", "systemManaged": true },
    { "id": "p-src",   "name": "source",      "dataType": "video", "systemManaged": true },
    { "id": "p-k1",    "name": "keyframe_1",  "dataType": "image", "systemManaged": true },
    { "id": "p-k2",    "name": "keyframe_2",  "dataType": "image", "systemManaged": true },
    { "id": "p-out",   "name": "video", "dataType": "video", "direction": "output" }
  ]
}
)JSON"));
	if (!Switched.IsValid())
	{
		return false;
	}

	const UnrealCanvasSchemaPins::FPlan Back =
		UnrealCanvasSchemaPins::PlanForSchema(Switched, Registry->FindService(TEXT("svc-old")), TSet<FString>());
	TestEqual(TEXT("reverse plan"), Describe(Back),
		TEXT("add:end_frame(image) remove:p-src remove:p-k1 remove:p-k2"));
	ExpectMintShape(*this, TEXT("reverse"), Back);

	// `start_frame` survives the round trip in both directions -- under `svc-old` it is the semantic name
	// of `startImage`, under `svc-new` it is the id, and the pin the user wired is the same pin
	// throughout. This is the one assertion that would still pass if the semantic index were dropped in
	// the ADD direction only, so it is worth stating for the reverse as well.
	TestFalse(TEXT("start_frame is not re-added on the way back"),
		Describe(Back).Contains(TEXT("add:start_frame")));
	TestFalse(TEXT("nor removed"), Back.RemoveIds.Contains(TEXT("p-start")));

	return true;
}

/**
 * A schema that does not resolve produces NO plan -- not an empty node.
 *
 * The single most damaging misreading available here: a registry that has not landed, or a model id
 * the server has retired, would strip every conditioning pin off the node and take the user's wiring
 * with it, on a canvas they only opened.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasSchemaPinsUnknownTest, "UnrealCanvas.SchemaPins.UnknownSchema", UnrealCanvasTest::Flags)

bool FUnrealCanvasSchemaPinsUnknownTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasSchemaPinsTest;

	const TSharedPtr<FJsonObject> Node = ParseNode(*this, TEXT(R"JSON(
{
  "id": "n1", "kind": "videoGenerator",
  "pins": [ { "id": "p-start", "name": "start_frame", "dataType": "image", "systemManaged": true } ]
}
)JSON"));
	if (!Node.IsValid())
	{
		return false;
	}

	const UnrealCanvasSchemaPins::FPlan Plan = UnrealCanvasSchemaPins::PlanForSchema(Node, nullptr, TSet<FString>());
	TestEqual(TEXT("unresolved model plans nothing"), Describe(Plan), TEXT("<empty>"));
	TestTrue(TEXT("IsEmpty agrees"), Plan.IsEmpty());

	// A null document is the same answer, and reaching it must not require a valid node either.
	TestTrue(TEXT("null node plans nothing"),
		UnrealCanvasSchemaPins::PlanForSchema(nullptr, nullptr, TSet<FString>()).IsEmpty());

	return true;
}

/**
 * Family shape: perSlotIndex beats the node's strategy, and inline members beat both.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasSchemaPinsFamilyTest, "UnrealCanvas.SchemaPins.Family", UnrealCanvasTest::Flags)

bool FUnrealCanvasSchemaPinsFamilyTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasSchemaPinsTest;

	const TSharedPtr<FUnrealCanvasServiceRegistry> Registry = LoadRegistry(*this);
	if (!Registry.IsValid())
	{
		return false;
	}

	// `bundleDefault: bound` -- the node asks for receptacles.
	const TSharedPtr<FJsonObject> BoundNode = ParseNode(*this, TEXT(R"JSON(
{ "id": "n1", "kind": "videoGenerator", "params": { "bundleDefault": "bound" }, "pins": [] }
)JSON"));
	if (!BoundNode.IsValid())
	{
		return false;
	}

	// A perSlotIndex family ignores that and opens inline slots anyway: a bound receptacle takes the
	// whole array down one wire, and the per-slot param would then have no pin to hang off. This is the
	// "video generator ignores its inputs" bug, and it is a plan-level rule rather than a widget one.
	const UnrealCanvasSchemaPins::FPlan Inline =
		UnrealCanvasSchemaPins::PlanForSchema(BoundNode, Registry->FindService(TEXT("svc-new")), TSet<FString>());
	// (`start_frame` rides along because this node starts empty; the assertion that matters is the
	// absence of an `add:keyframe(image)[bundle]` receptacle and the presence of the two inline slots.)
	TestEqual(TEXT("perSlotIndex family stays inline under a bound node"), Describe(Inline),
		TEXT("add:start_frame(image) add:source(video) add:keyframe_1(image) add:keyframe_2(image)"));

	// The same node against a family with no perSlotIndex gets the receptacle it asked for -- ONE pin,
	// marked bundle, not two inline slots.
	const UnrealCanvasSchemaPins::FPlan Bound =
		UnrealCanvasSchemaPins::PlanForSchema(BoundNode, Registry->FindService(TEXT("svc-bundle")), TSet<FString>());
	TestEqual(TEXT("bundleable family under a bound node is a receptacle"), Describe(Bound),
		TEXT("add:images(image)[bundle]"));
	ExpectMintShape(*this, TEXT("bound"), Bound);

	// Default strategy is inline, so the same schema against a node with no bundleDefault opens slots.
	const TSharedPtr<FJsonObject> PlainNode = ParseNode(*this, TEXT(R"JSON(
{ "id": "n1", "kind": "imageGenerator", "pins": [] }
)JSON"));
	if (!PlainNode.IsValid())
	{
		return false;
	}
	TestEqual(TEXT("bundleable family under a default node is inline"),
		Describe(UnrealCanvasSchemaPins::PlanForSchema(
			PlainNode, Registry->FindService(TEXT("svc-bundle")), TSet<FString>())),
		TEXT("add:images_1(image) add:images_2(image)"));

	// Inline-adopt: members already in the document ARE the family, so the receptacle beside them is a
	// shadow -- it presents the same family twice with only one of the two wired, which is precisely
	// what makes the node look connected and dispatch empty. It goes even though the node's strategy
	// still says bound.
	const TSharedPtr<FJsonObject> MixedNode = ParseNode(*this, TEXT(R"JSON(
{
  "id": "n1", "kind": "imageGenerator",
  "params": { "bundleDefault": "bound" },
  "pins": [
    { "id": "p-bundle", "name": "images",   "dataType": "image", "bundle": true, "systemManaged": true },
    { "id": "p-m1",     "name": "images_1", "dataType": "image", "systemManaged": true }
  ]
}
)JSON"));
	if (!MixedNode.IsValid())
	{
		return false;
	}
	TestEqual(TEXT("inline members drop the shadowing receptacle"),
		Describe(UnrealCanvasSchemaPins::PlanForSchema(
			MixedNode, Registry->FindService(TEXT("svc-bundle")), TSet<FString>())),
		TEXT("remove:p-bundle"));

	// A slot past the new cap is not declared any more. `images_9` against a max of 8 -- the case a
	// switch from a wider provider to a narrower one produces, and the only removal here that turns on
	// arithmetic rather than on a lookup.
	const TSharedPtr<FJsonObject> OverflowNode = ParseNode(*this, TEXT(R"JSON(
{
  "id": "n1", "kind": "imageGenerator",
  "pins": [
    { "id": "p-m1", "name": "images_1", "dataType": "image", "systemManaged": true },
    { "id": "p-m9", "name": "images_9", "dataType": "image", "systemManaged": true }
  ]
}
)JSON"));
	if (!OverflowNode.IsValid())
	{
		return false;
	}
	TestEqual(TEXT("a slot past the cap is dropped, the one inside it is kept"),
		Describe(UnrealCanvasSchemaPins::PlanForSchema(
			OverflowNode, Registry->FindService(TEXT("svc-bundle")), TSet<FString>())),
		TEXT("remove:p-m9"));

	return true;
}

/**
 * Visibility: a scalar whose gate closed is gone, a FAMILY whose gate closed is not.
 *
 * The asymmetry is deliberate and is the test's whole point. A mutually-exclusive input set (Luma's
 * generate/edit/reframe) is expressed by gating scalars, so a closed gate genuinely means the model
 * stopped offering that input. A gated family is one a mode flip brings back, and destroying its
 * slots on the way out would make flipping the mode and flipping it back lossy.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasSchemaPinsVisibilityTest, "UnrealCanvas.SchemaPins.Visibility", UnrealCanvasTest::Flags)

bool FUnrealCanvasSchemaPinsVisibilityTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasSchemaPinsTest;

	const TSharedPtr<FUnrealCanvasServiceRegistry> Registry = LoadRegistry(*this);
	if (!Registry.IsValid())
	{
		return false;
	}

	const FUnrealCanvasServiceSchema* NewSchema = Registry->FindService(TEXT("svc-new"));

	// Mode open: `mask` is declared, and so is the `extra` family.
	const TSharedPtr<FJsonObject> EditNode = ParseNode(*this, TEXT(R"JSON(
{
  "id": "n1", "kind": "videoGenerator",
  "params": { "mode": "edit" },
  "pins": [
    { "id": "p-start", "name": "start_frame", "dataType": "image", "systemManaged": true },
    { "id": "p-src",   "name": "source",      "dataType": "video", "systemManaged": true },
    { "id": "p-k1",    "name": "keyframe_1",  "dataType": "image", "systemManaged": true },
    { "id": "p-k2",    "name": "keyframe_2",  "dataType": "image", "systemManaged": true }
  ]
}
)JSON"));
	if (!EditNode.IsValid())
	{
		return false;
	}
	TestEqual(TEXT("an open gate adds the gated pins"),
		Describe(UnrealCanvasSchemaPins::PlanForSchema(EditNode, NewSchema, TSet<FString>())),
		TEXT("add:mask(image) add:extra_1(image)"));

	// Same node, now carrying both gated pins, with the gate shut.
	const TSharedPtr<FJsonObject> GenerateNode = ParseNode(*this, TEXT(R"JSON(
{
  "id": "n1", "kind": "videoGenerator",
  "params": { "mode": "generate" },
  "pins": [
    { "id": "p-start", "name": "start_frame", "dataType": "image", "systemManaged": true },
    { "id": "p-src",   "name": "source",      "dataType": "video", "systemManaged": true },
    { "id": "p-mask",  "name": "mask",        "dataType": "image", "systemManaged": true },
    { "id": "p-k1",    "name": "keyframe_1",  "dataType": "image", "systemManaged": true },
    { "id": "p-k2",    "name": "keyframe_2",  "dataType": "image", "systemManaged": true },
    { "id": "p-x1",    "name": "extra_1",     "dataType": "image", "systemManaged": true }
  ]
}
)JSON"));
	if (!GenerateNode.IsValid())
	{
		return false;
	}
	// `mask` goes; `extra_1` stays even though its family is invisible.
	TestEqual(TEXT("a closed gate drops the scalar and keeps the family slot"),
		Describe(UnrealCanvasSchemaPins::PlanForSchema(GenerateNode, NewSchema, TSet<FString>())),
		TEXT("remove:p-mask"));

	return true;
}

/**
 * What is never removed: a wired pin, and a pin this system did not mint.
 *
 * The deliberate deviation from the web, and the reason it is a test rather than a comment. The web
 * severs the edge; this reports the pin as stranded and leaves the wiring alone, because a severed
 * edge is a silent, un-inspectable loss on a gesture that changed one dropdown. If that ever
 * regresses it will regress quietly -- the node will simply look tidier.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasSchemaPinsStrandedTest, "UnrealCanvas.SchemaPins.Stranded", UnrealCanvasTest::Flags)

bool FUnrealCanvasSchemaPinsStrandedTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasSchemaPinsTest;

	const TSharedPtr<FUnrealCanvasServiceRegistry> Registry = LoadRegistry(*this);
	if (!Registry.IsValid())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Node = ParseNode(*this, TEXT(R"JSON(
{
  "id": "n1", "kind": "videoGenerator",
  "pins": [
    { "id": "p-end",     "name": "end_frame", "dataType": "image", "systemManaged": true },
    { "id": "p-end2",    "name": "tail",      "dataType": "image", "systemManaged": true },
    { "id": "p-authored","name": "bespoke",   "dataType": "image" }
  ]
}
)JSON"));
	if (!Node.IsValid())
	{
		return false;
	}

	// `p-end` is wired, `p-end2` is not, and neither is declared by `svc-new`. `p-authored` is not
	// declared either and is not system-managed, so it is not this plan's to touch at all -- that is
	// the entire job the `systemManaged` flag does in the document.
	TSet<FString> Connected;
	Connected.Add(TEXT("p-end"));

	const UnrealCanvasSchemaPins::FPlan Plan =
		UnrealCanvasSchemaPins::PlanForSchema(Node, Registry->FindService(TEXT("svc-new")), Connected);

	TestEqual(TEXT("wired stays and is reported, unwired goes, authored is untouched"), Describe(Plan),
		TEXT("add:start_frame(image) add:source(video) add:keyframe_1(image) add:keyframe_2(image) "
			 "remove:p-end2 strand:p-end"));

	// Stated separately because it is the assertion that matters and the string above could satisfy it
	// by accident if the two lists were ever swapped.
	TestFalse(TEXT("a wired pin is never in RemoveIds"), Plan.RemoveIds.Contains(TEXT("p-end")));

	// An empty connected set is legal and means "nothing is wired" -- passing one on a node that IS
	// wired turns this protection off, which is why the caller must build the real set.
	const UnrealCanvasSchemaPins::FPlan Unprotected =
		UnrealCanvasSchemaPins::PlanForSchema(Node, Registry->FindService(TEXT("svc-new")), TSet<FString>());
	TestTrue(TEXT("with no connection info the same pin is removable"),
		Unprotected.RemoveIds.Contains(TEXT("p-end")));

	return true;
}

/**
 * A conditional cap of zero means the family is not there.
 *
 * This is `luma-agents-ray-3-2` transcribed: `keyframe` declares `max: 4` and a `maxWhen` narrowing
 * it to 0 unless `lumaVideoMode` is "edit". Reading only `max` -- which this code did until the test
 * fixture was written against the live registry -- opens two keyframe slots on every Ray 3.2 node in
 * generate mode: pins the web does not draw and the provider does not read, on the exact model the
 * "select a model in video generator" report is about.
 *
 * Two of the 34 variadic families in the current 82-schema registry carry a `maxWhen`. That is few
 * enough to have been missed by inspection and more than enough to be wrong in front of the user.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasSchemaPinsCapTest, "UnrealCanvas.SchemaPins.ConditionalCap", UnrealCanvasTest::Flags)

bool FUnrealCanvasSchemaPinsCapTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasSchemaPinsTest;

	const TSharedPtr<FUnrealCanvasServiceRegistry> Registry = LoadRegistry(*this);
	if (!Registry.IsValid())
	{
		return false;
	}

	const FUnrealCanvasServiceSchema* Capped = Registry->FindService(TEXT("svc-capped"));
	if (!Capped)
	{
		AddError(TEXT("fixture schema svc-capped is missing"));
		return false;
	}

	// The cap is read off the schema, so assert it directly before asserting what it causes -- a plan
	// that came out empty for the wrong reason would otherwise read as a pass.
	{
		FUnrealCanvasVisibilityContext Generate;
		Generate.Params = MakeShared<FJsonObject>();
		Generate.Params->SetStringField(TEXT("mode"), TEXT("generate"));

		FUnrealCanvasVisibilityContext Edit;
		Edit.Params = MakeShared<FJsonObject>();
		Edit.Params->SetStringField(TEXT("mode"), TEXT("edit"));

		const FUnrealCanvasServicePin& Family = Capped->Pins[0];
		TestEqual(TEXT("narrowed cap outside the mode"), Family.GetEffectiveMax(Generate), 0);
		TestEqual(TEXT("declared cap inside the mode"), Family.GetEffectiveMax(Edit), 4);

		// Capacity is the DECLARED width and must not follow the narrowing -- a run request reserving
		// against the live answer would refuse to send inputs the user can still see.
		TestEqual(TEXT("capacity is unnarrowed"), Family.GetCapacity(), 4);
	}

	const TSharedPtr<FJsonObject> GenerateNode = ParseNode(*this, TEXT(R"JSON(
{ "id": "n1", "kind": "videoGenerator", "params": { "mode": "generate" }, "pins": [] }
)JSON"));
	const TSharedPtr<FJsonObject> EditNode = ParseNode(*this, TEXT(R"JSON(
{ "id": "n1", "kind": "videoGenerator", "params": { "mode": "edit" }, "pins": [] }
)JSON"));
	if (!GenerateNode.IsValid() || !EditNode.IsValid())
	{
		return false;
	}

	TestEqual(TEXT("a zero cap opens no slots"),
		Describe(UnrealCanvasSchemaPins::PlanForSchema(GenerateNode, Capped, TSet<FString>())), TEXT("<empty>"));
	TestEqual(TEXT("the same family opens inside the mode"),
		Describe(UnrealCanvasSchemaPins::PlanForSchema(EditNode, Capped, TSet<FString>())),
		TEXT("add:keyframe_1(image) add:keyframe_2(image)"));

	// Leaving the mode retires slots that are already there. Unlike a `visibleIf` family -- whose slots
	// are kept precisely so the flip is reversible -- a narrowed cap is the schema stating the family's
	// width, and the web's own keep() compares against the narrowed value.
	const TSharedPtr<FJsonObject> LeavingNode = ParseNode(*this, TEXT(R"JSON(
{
  "id": "n1", "kind": "videoGenerator",
  "params": { "mode": "generate" },
  "pins": [
    { "id": "p-k1", "name": "keyframe_1", "dataType": "image", "systemManaged": true },
    { "id": "p-k2", "name": "keyframe_2", "dataType": "image", "systemManaged": true }
  ]
}
)JSON"));
	if (!LeavingNode.IsValid())
	{
		return false;
	}
	TestEqual(TEXT("leaving the mode retires the slots"),
		Describe(UnrealCanvasSchemaPins::PlanForSchema(LeavingNode, Capped, TSet<FString>())),
		TEXT("remove:p-k1 remove:p-k2"));

	// ...but a WIRED slot is stranded rather than cut, which is where this client is deliberately more
	// conservative than the web. A keyframe slot is exactly the shape most likely to be holding the
	// user's reference image, and the web drops it with its edge.
	TSet<FString> Connected;
	Connected.Add(TEXT("p-k1"));
	TestEqual(TEXT("a wired slot survives the retirement"),
		Describe(UnrealCanvasSchemaPins::PlanForSchema(LeavingNode, Capped, Connected)),
		TEXT("remove:p-k2 strand:p-k1"));

	return true;
}

/**
 * Pin naming: a uniquely claimed semantic names the pin, a contested one does not.
 *
 * The claim key is (semantic, DATATYPE), not the semantic alone, and the difference is load-bearing:
 * several live schemas tag an image pin and a video pin `reference` at once, and under a
 * semantic-only key each would look contested and keep its provider id -- the opposite of what the
 * pairing means, and enough to make a switch between two such providers add duplicate pins.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasSchemaPinsNamingTest, "UnrealCanvas.SchemaPins.Naming", UnrealCanvasTest::Flags)

bool FUnrealCanvasSchemaPinsNamingTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasSchemaPinsTest;

	const TSharedPtr<FUnrealCanvasServiceRegistry> Registry = LoadRegistry(*this);
	if (!Registry.IsValid())
	{
		return false;
	}

	const FUnrealCanvasServiceSchema* Contested = Registry->FindService(TEXT("svc-contested"));
	if (!Contested)
	{
		AddError(TEXT("fixture schema svc-contested is missing"));
		return false;
	}

	// Two image pins claim `reference`, so neither may be named for it -- naming one would make WHICH
	// one a matter of declaration order.
	TestEqual(TEXT("contested semantic keeps its id (a)"),
		UnrealCanvasSchemaPins::PinNameForSpec(*Contested, TEXT("refA")), TEXT("refA"));
	TestEqual(TEXT("contested semantic keeps its id (b)"),
		UnrealCanvasSchemaPins::PinNameForSpec(*Contested, TEXT("refB")), TEXT("refB"));

	// The VIDEO pin claiming the same semantic is uniquely claimed at its own dataType, so it is named
	// for it. This mirrors the web exactly (`scalarSemanticClaims` keys the same pair) and is the
	// behaviour that keeps a video reference recognisable across providers.
	//
	// It also means a schema declaring exactly one image `reference` AND one video `reference` would
	// name both pins `reference`. No live schema does -- swept over all 82 in the current registry,
	// zero collisions -- but it is a property of the shared rule rather than of this implementation, so
	// if it ever appears both clients produce it and the fix belongs in the vocabulary, not here.
	TestEqual(TEXT("same semantic at another dataType is still uniquely claimed"),
		UnrealCanvasSchemaPins::PinNameForSpec(*Contested, TEXT("refVideo")), TEXT("reference"));

	TestEqual(TEXT("a sole claimant is named for its semantic"),
		UnrealCanvasSchemaPins::PinNameForSpec(*Contested, TEXT("soleMask")), TEXT("mask"));

	// A variadic pin is NEVER named for a semantic: the family root has to round-trip through
	// `<root>_<N>`, so renaming it would break every member name the document already carries.
	const FUnrealCanvasServiceSchema* NewSchema = Registry->FindService(TEXT("svc-new"));
	TestEqual(TEXT("a variadic family keeps its id"),
		UnrealCanvasSchemaPins::PinNameForSpec(*NewSchema, TEXT("keyframe")), TEXT("keyframe"));

	// An id the schema does not declare answers with itself rather than with an empty string -- callers
	// use this to name pins they are about to look up, and an empty name would look like a match.
	TestEqual(TEXT("an unknown id passes through"),
		UnrealCanvasSchemaPins::PinNameForSpec(*NewSchema, TEXT("nope")), TEXT("nope"));

	return true;
}

/**
 * A retyped pin is not the same pin.
 *
 * Two providers can declare an input under one id at different dataTypes (`reference` as an image on
 * one, as a video on another). Matching on the name alone would leave the old pin in place with the
 * wrong wire type, so the node would refuse a connection the model accepts and accept one it cannot
 * read. Cheap to get wrong, invisible until someone tries to wire it.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasSchemaPinsRetypeTest, "UnrealCanvas.SchemaPins.Retype", UnrealCanvasTest::Flags)

bool FUnrealCanvasSchemaPinsRetypeTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasSchemaPinsTest;

	const TSharedPtr<FUnrealCanvasServiceRegistry> Registry = LoadRegistry(*this);
	if (!Registry.IsValid())
	{
		return false;
	}

	// The node carries `source` as an IMAGE; `svc-new` declares it as a video.
	const TSharedPtr<FJsonObject> Node = ParseNode(*this, TEXT(R"JSON(
{
  "id": "n1", "kind": "videoGenerator",
  "pins": [
    { "id": "p-start", "name": "start_frame", "dataType": "image", "systemManaged": true },
    { "id": "p-src",   "name": "source",      "dataType": "image", "systemManaged": true },
    { "id": "p-k1",    "name": "keyframe_1",  "dataType": "video", "systemManaged": true }
  ]
}
)JSON"));
	if (!Node.IsValid())
	{
		return false;
	}

	// Both the scalar and the family member are replaced rather than kept: the old ones go, and the
	// correctly-typed ones are minted in their place.
	TestEqual(TEXT("a retyped pin is replaced, not adopted"),
		Describe(UnrealCanvasSchemaPins::PlanForSchema(
			Node, Registry->FindService(TEXT("svc-new")), TSet<FString>())),
		TEXT("add:source(video) add:keyframe_1(image) add:keyframe_2(image) remove:p-src remove:p-k1"));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
