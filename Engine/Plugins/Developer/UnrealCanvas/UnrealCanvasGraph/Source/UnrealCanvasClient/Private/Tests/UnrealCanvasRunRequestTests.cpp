// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasRunRequest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "UnrealCanvasBoardContainer.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardFileContainer.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasPendingExecutions.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasServerClient.h"
#include "UnrealCanvasServiceRegistry.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/UnrealCanvasTestContainer.h"
#include "Tests/UnrealCanvasTestManifest.h"

/**
 * What a run request has to get right, checked without a server, an editor, or a generation.
 *
 * The builder is pure by design precisely so this file can exist: every rule it implements is a
 * rule about two documents (the canvas and the service schema) agreeing, and both are available as
 * text. A rule that can only be checked by running a generation is a rule nobody checks twice.
 *
 * The failure mode these tests exist for is not a crash. It is a request the server accepts, the
 * provider bills for, and the user cannot tell apart from a correct one -- a reference image sent
 * under a key the body template never reads, a mesh dropped on the way to a rigger, four views
 * arriving in the wrong order. Every assertion below is one of those.
 */
namespace UnrealCanvasRunRequestTest
{
	/**
	 * A manifest with the three shapes the builder branches on: a kind that is service-backed under
	 * `modelId`, one service-backed under `model` (the key is NOT uniform, which is the whole reason
	 * the manifest carries it), and one that is not service-backed at all.
	 */
	const FString RunFixtureManifest = UnrealCanvasTest::AtCurrentSchemaVersion(TEXT(R"JSON(
{
  "schemaVersion": 1,
  "generator": "test fixture",
  "categories": ["Input", "Generate"],
  "dataTypes": [
    { "name": "image", "color": "#4B94E8" },
    { "name": "video", "color": "#8BE84B" },
    { "name": "mesh",  "color": "#E8B44B" },
    { "name": "text",  "color": "#EE6AB9" }
  ],
  "compatibility": {
    "wiring":     { "image": ["image"], "video": ["video"], "mesh": ["mesh"], "text": ["text"] },
    "suggestion": { "image": ["image"], "video": ["video"], "mesh": ["mesh"], "text": ["text"] },
    "bundleRule": "bothBundlesAndExactElementType",
    "objectRefCovariance": "sourceChainMustContainTargetLeaf"
  },
  "kinds": [
    {
      "kind": "textInput", "label": "Text Input", "color": "#fde68a", "category": "Input",
      "name": "Text Input",
      "pins": [ { "name": "text", "dataType": "text", "direction": "output" } ],
      "params": { "text": "" }
    },
    {
      "kind": "imageGenerator", "label": "Image Generator", "color": "#7cb9e8", "category": "Generate",
      "name": "Image Generator",
      "serviceCategory": "image-generator",
      "modelParamKey": "modelId",
      "pins": [
        { "name": "prompt",   "dataType": "text",  "direction": "input" },
        { "name": "Image[]",  "dataType": "image", "direction": "input", "bundle": true },
        { "name": "image",     "dataType": "image", "direction": "output" },
        { "name": "annotated", "dataType": "image", "direction": "output" }
      ],
      "params": { "modelId": "fixture-image", "numOutputs": 1 }
    },
    {
      "kind": "videoGenerator", "label": "Video Generator", "color": "#7cb9e8", "category": "Generate",
      "name": "Video Generator",
      "serviceCategory": "video-generator",
      "modelParamKey": "model",
      "pins": [
        { "name": "prompt",      "dataType": "text",  "direction": "input" },
        { "name": "start_frame", "dataType": "image", "direction": "input" },
        { "name": "Image[]",     "dataType": "image", "direction": "input", "bundle": true },
        { "name": "video",       "dataType": "video", "direction": "output" }
      ],
      "params": { "model": "fixture-video" }
    },
    {
      "kind": "autoRig", "label": "Auto Rig", "color": "#7cb9e8", "category": "Generate",
      "name": "Auto Rig",
      "serviceCategory": "rigging",
      "modelParamKey": "modelId",
      "pins": [
        { "name": "mesh",       "dataType": "mesh", "direction": "input" },
        { "name": "riggedMesh", "dataType": "mesh", "direction": "output" }
      ],
      "params": { "modelId": "fixture-rig" }
    },
    {
      "kind": "llm", "label": "LLM", "color": "#7cb9e8", "category": "Generate",
      "name": "LLM",
      "pins": [ { "name": "text", "dataType": "text", "direction": "output" } ],
      "params": { "provider": "anthropic" }
    }
  ]
}
)JSON"));

	/**
	 * Schemas that reproduce the four declaration styles found in the live registry, including the
	 * two that are actively misleading if read naively:
	 *
	 *  - `fixture-image` declares `apiKey: "references"` and its body reads `{{inputs.image}}`. Four
	 *    real GenMedia image models do exactly this. `apiKey ?? id` -- what the video adapters use --
	 *    would send the reference set under a key the request ignores, and generate from the prompt.
	 *  - `fixture-rig` declares NO inputs at all and reads `{{inputs.mesh}}`. `model_skintokens` does
	 *    exactly this, and the input it fails to declare is the entire subject of a rig.
	 *
	 * `fixture-image`'s aspect param is typed `aspectRatio` rather than `select`, and that is not
	 * cosmetic: the registry's Auto-default injection keys off the TYPE, so a fixture that spells the
	 * same param as a select is a schema the sentinel never reaches -- which is how a request that
	 * sends `match` to a provider went unnoticed through a suite that builds this schema's params on
	 * every run.
	 */
	const TCHAR* const RunFixtureRegistry = TEXT(R"JSON(
{
  "services": {
    "fixture-image": {
      "id": "fixture-image", "kind": "service", "label": "Fixture Image",
      "category": "image-generator", "provider": "fixture", "auth": "none",
      "params": [
        { "key": "aspectRatio", "label": "Aspect", "type": "aspectRatio", "default": "1:1",
          "options": [ "1:1", "16:9" ] },
        { "key": "steps", "label": "Steps", "type": "slider", "default": 20, "min": 1, "max": 50 }
      ],
      "pins": [
        { "id": "image", "label": "Reference", "dataType": "image", "apiKey": "references",
          "variadic": { "min": 0, "max": 4, "defaultCount": 1 } }
      ],
      "transport": {
        "kind": "rest-poll",
        "submit": {
          "method": "POST", "url": "https://example.invalid/img", "encoding": "json",
          "body": { "prompt": "{{params.prompt}}", "image": "{{inputs.image}}", "ar": "{{params.aspectRatio}}" }
        }
      }
    },
    "fixture-video": {
      "id": "fixture-video", "kind": "service", "label": "Fixture Video",
      "category": "video-generator", "provider": "fixture", "auth": "none",
      "params": [ { "key": "duration", "label": "Duration", "type": "select", "default": "5s",
                    "options": [ { "value": "5s", "label": "5s" } ] } ],
      "pins": [
        { "id": "start_frame", "label": "Start", "dataType": "image", "apiKey": "image" },
        { "id": "reference",   "label": "Refs",  "dataType": "image", "apiKey": "references",
          "variadic": { "min": 0, "max": 3, "defaultCount": 1 } }
      ],
      "transport": {
        "kind": "rest-poll",
        "submit": {
          "method": "POST", "url": "https://example.invalid/vid", "encoding": "json",
          "body": { "image": "{{inputs.image}}", "references": "{{inputs.references}}",
                    "duration_seconds": "{{params.durationStr}}", "duration_num": "{{params.duration}}",
                    "seed": { "$if": "{{params.seed}}", "value": "{{params.seed}}" } }
        }
      }
    },
    "fixture-rig": {
      "id": "fixture-rig", "kind": "service", "label": "Fixture Rig",
      "category": "rigging", "provider": "fixture", "auth": "none",
      "params": [ { "key": "numBeams", "label": "Beams", "type": "slider", "default": 10, "min": 1, "max": 30 } ],
      "pins": [],
      "transport": {
        "kind": "rest-poll",
        "submit": {
          "method": "POST", "url": "https://example.invalid/rig", "encoding": "json",
          "body": { "mesh": "{{inputs.mesh}}", "beams": "{{params.numBeams}}" }
        }
      }
    },
    "fixture-multiview": {
      "id": "fixture-multiview", "kind": "service", "label": "Fixture Multiview",
      "category": "mesh-generator", "provider": "fixture", "auth": "none",
      "params": [],
      "pins": [],
      "imageSlots": [
        { "key": "frontImage", "label": "Front" }, { "key": "backImage",  "label": "Back" },
        { "key": "leftImage",  "label": "Left"  }, { "key": "rightImage", "label": "Right" }
      ],
      "meshMetadata": { "multiview": "namedViews" },
      "transport": {
        "kind": "rest-poll",
        "submit": {
          "method": "POST", "url": "https://example.invalid/mv", "encoding": "json",
          "body": { "front": "{{inputs.frontImage}}", "back": "{{inputs.backImage}}",
                    "left": "{{inputs.leftImage}}", "right": "{{inputs.rightImage}}" }
        }
      }
    },
    "fixture-plural": {
      "id": "fixture-plural", "kind": "service", "label": "Fixture Plural",
      "category": "mesh-generator", "provider": "fixture", "auth": "none",
      "params": [], "pins": [],
      "imageSlots": [ { "key": "image", "label": "Image" } ],
      "maxImageSlots": 8,
      "meshMetadata": { "multiview": "images", "maxImages": 8 },
      "transport": {
        "kind": "rest-poll",
        "submit": {
          "method": "POST", "url": "https://example.invalid/plural", "encoding": "json",
          "body": { "images": "{{inputs.images}}" }
        }
      }
    }
  }
}
)JSON");

	/**
	 * One canvas exercising every routing branch at once.
	 *
	 * `img-1` is the interesting node: a prompt pin fed by a text node, two bundle-member image pins
	 * (`Image 1`/`Image 2` -- the names a real document carries, which match NO schema pin, which is
	 * why type-order matching has to exist), and a video pin the schema takes no input for.
	 *
	 * The unroutable pin is deliberately of a DIFFERENT media family, because on an image schema no
	 * image pin can be unroutable and that is correct: the live corpus names spare image pins
	 * `Image 1..9`, `Source Image`, `gridImage`, `wide`, `warm`, `ref` and a dozen other things, and
	 * every one of them is a reference image. Type-order matching sweeping them into the reference
	 * set IS the behaviour. What has nowhere to go is a pin the model cannot take at all -- which is
	 * what a node is left holding after its model is switched to one with a narrower input surface.
	 */
	const TCHAR* const RunFixtureCanvas = TEXT(R"JSON(
{
  "id": "cnv-fixture",
  "name": "Fixture",
  "nodes": [
    {
      "id": "txt-1", "kind": "textInput", "name": "Prompt", "x": 0, "y": 0,
      "params": { "text": "a hedgehog wearing a monocle" },
      "pins": [ { "id": "p-txt-out", "name": "text", "dataType": "text", "direction": "output" } ]
    },
    {
      "id": "src-a", "kind": "imageGenerator", "name": "Source A", "x": 0, "y": 200,
      "params": { "modelId": "fixture-image" },
      "pins": [ { "id": "p-a-out", "name": "image", "dataType": "image", "direction": "output" } ],
      "versions": [
        { "id": "v-a", "type": "result",
          "metadata": { "_outputValues": { "image": "C:/store/blobs/aa/source-a.png" } } }
      ],
      "activeVersionIndex": 0
    },
    {
      "id": "src-b", "kind": "imageGenerator", "name": "Source B", "x": 0, "y": 400,
      "params": { "modelId": "fixture-image" },
      "pins": [ { "id": "p-b-out", "name": "image", "dataType": "image", "direction": "output" } ],
      "versions": [
        { "id": "v-b", "type": "result",
          "metadata": { "_outputValues": { "image": "C:/store/blobs/bb/source-b.png" } } }
      ],
      "activeVersionIndex": 0
    },
    {
      "id": "img-1", "kind": "imageGenerator", "name": "Generate", "x": 400, "y": 200,
      "params": { "modelId": "fixture-image", "aspectRatio": "16:9", "bundlePorts": { "Image[]": { "strategy": "inline" } } },
      "pins": [
        { "id": "p-prompt", "name": "prompt",  "dataType": "text",  "direction": "input" },
        { "id": "p-img-1",  "name": "Image 1", "dataType": "image", "direction": "input", "systemManaged": true },
        { "id": "p-img-2",  "name": "Image 2", "dataType": "image", "direction": "input" },
        { "id": "p-vid",    "name": "Video Ref", "dataType": "video", "direction": "input" },
        { "id": "p-out",    "name": "image",     "dataType": "image", "direction": "output" },
        { "id": "p-ann",    "name": "annotated", "dataType": "image", "direction": "output" }
      ]
    },
    {
      "id": "rig-1", "kind": "autoRig", "name": "Rig", "x": 800, "y": 200,
      "params": { "modelId": "fixture-rig" },
      "pins": [
        { "id": "p-rig-in",  "name": "mesh",       "dataType": "mesh", "direction": "input" },
        { "id": "p-rig-out", "name": "riggedMesh", "dataType": "mesh", "direction": "output" }
      ]
    },
    {
      "id": "mesh-src", "kind": "imageGenerator", "name": "Mesh Source", "x": 600, "y": 400,
      "params": { "modelId": "fixture-image" },
      "pins": [ { "id": "p-m-out", "name": "mesh", "dataType": "mesh", "direction": "output" } ],
      "versions": [
        { "id": "v-m", "type": "result",
          "metadata": { "_outputValues": { "mesh": "C:/store/blobs/cc/thing.glb" } } }
      ],
      "activeVersionIndex": 0
    },
    {
      "id": "llm-1", "kind": "llm", "name": "Assistant", "x": 0, "y": 600,
      "params": { "provider": "anthropic" },
      "pins": [ { "id": "p-llm-out", "name": "text", "dataType": "text", "direction": "output" } ]
    },
    {
      "id": "img-empty", "kind": "imageGenerator", "name": "Unfed", "x": 400, "y": 600,
      "params": { "modelId": "fixture-image" },
      "pins": [
        { "id": "p-e-in",  "name": "Image 1", "dataType": "image", "direction": "input" },
        { "id": "p-e-out", "name": "image",   "dataType": "image", "direction": "output" }
      ]
    },
    {
      "id": "vid-default", "kind": "videoGenerator", "name": "Video Default", "x": 800, "y": 600,
      "params": { "model": "fixture-video" },
      "pins": [ { "id": "p-vd-out", "name": "video", "dataType": "video", "direction": "output" } ]
    },
    {
      "id": "vid-picked", "kind": "videoGenerator", "name": "Video Picked", "x": 800, "y": 800,
      "params": { "model": "fixture-video", "duration": "10s" },
      "pins": [ { "id": "p-vp-out", "name": "video", "dataType": "video", "direction": "output" } ]
    },
    {
      "id": "vid-numeric", "kind": "videoGenerator", "name": "Video Numeric", "x": 800, "y": 1000,
      "params": { "model": "fixture-video", "duration": 8 },
      "pins": [ { "id": "p-vn-out", "name": "video", "dataType": "video", "direction": "output" } ]
    }
  ],
  "edges": [
    { "id": "e1", "sourceNodeId": "txt-1",    "sourcePinId": "p-txt-out", "targetNodeId": "img-1", "targetPinId": "p-prompt" },
    { "id": "e2", "sourceNodeId": "src-a",    "sourcePinId": "p-a-out",   "targetNodeId": "img-1", "targetPinId": "p-img-1" },
    { "id": "e3", "sourceNodeId": "src-b",    "sourcePinId": "p-b-out",   "targetNodeId": "img-1", "targetPinId": "p-img-2" },
    { "id": "e4", "sourceNodeId": "src-a",    "sourcePinId": "p-a-out",   "targetNodeId": "img-1", "targetPinId": "p-vid" },
    { "id": "e5", "sourceNodeId": "mesh-src", "sourcePinId": "p-m-out",   "targetNodeId": "rig-1", "targetPinId": "p-rig-in" },
    { "id": "e6", "sourceNodeId": "llm-1",    "sourcePinId": "p-llm-out", "targetNodeId": "img-empty", "targetPinId": "p-e-in" }
  ]
}
)JSON");

	/** A canvas held in a string. Test-local for the same reason FUnrealCanvasBoardDoc's own tests keep
	 *  one: nothing here may touch a disk, so any difference is the builder's. */
	// The in-memory document backend, shared by every headless suite in this module. Was a copy here,
	// and in four other test files; see UnrealCanvasTestContainer.h on why five of them accumulated.
	using UnrealCanvasTest::FMemoryContainer;

	/** A node built from JSON text, for the output-pin mapper (which takes a node, not a document). */
	TSharedPtr<FJsonObject> ParseObject(const TCHAR* Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(FString(Json));
		FJsonSerializer::Deserialize(Reader, Object);
		return Object;
	}

	/** The wire value of one input key, as a string or as a joined array -- so an assertion can say
	 *  what it expected in one line rather than walking a JSON value by hand. */
	FString DescribeInput(const TSharedPtr<FJsonObject>& Inputs, const TCHAR* Key)
	{
		if (!Inputs.IsValid())
		{
			return TEXT("<no inputs>");
		}
		const TSharedPtr<FJsonValue> Value = Inputs->TryGetField(Key);
		if (!Value.IsValid())
		{
			return TEXT("<absent>");
		}
		if (Value->Type == EJson::Array)
		{
			TArray<FString> Parts;
			for (const TSharedPtr<FJsonValue>& Element : Value->AsArray())
			{
				Parts.Add(Element.IsValid() ? Element->AsString() : TEXT("<null>"));
			}
			return FString::Printf(TEXT("[%s]"), *FString::Join(Parts, TEXT(", ")));
		}
		return Value->AsString();
	}
}

// ── Output pin mapping ───────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRunRequestOutputPinsTest, "UnrealCanvas.RunRequest.OutputPins", UnrealCanvasTest::Flags)

bool FUnrealCanvasRunRequestOutputPinsTest::RunTest(const FString&)
{
	using namespace UnrealCanvasRunRequestTest;

	// Two image-typed outputs. `image` claims the key by NAME; `annotated` must NOT also claim it by
	// type, because a coin flip here writes the generated picture onto the annotation pin.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(TEXT(R"JSON(
{ "id": "n", "pins": [
  { "id": "pi", "name": "image",     "dataType": "image", "direction": "output" },
  { "id": "pa", "name": "annotated", "dataType": "image", "direction": "output" },
  { "id": "px", "name": "prompt",    "dataType": "text",  "direction": "input" }
] })JSON"));

		const TArray<FUnrealCanvasRunOutputPin> Mapped = FUnrealCanvasRunRequest::MapOutputPins(Node);
		TestEqual(TEXT("one entry per output pin, no type alias when two pins share a type"), Mapped.Num(), 2);
		if (Mapped.Num() == 2)
		{
			TestEqual(TEXT("image keyed by its own name"), Mapped[0].Key, FString(TEXT("image")));
			TestEqual(TEXT("image pin id carried for _contentHashes"), Mapped[0].PinId, FString(TEXT("pi")));
			TestEqual(TEXT("annotated keyed by its own name"), Mapped[1].Key, FString(TEXT("annotated")));
		}
		TestFalse(TEXT("input pins are never mapped"),
			Mapped.ContainsByPredicate([](const FUnrealCanvasRunOutputPin& P) { return P.PinName == TEXT("prompt"); }));
	}

	// Output pins whose names differ from their types DO get aliases -- one per type, because each
	// type here has exactly one candidate and there is nothing to be ambiguous with. Without them a
	// `result` pin never receives the `mesh` output, and a mesh service's preview render has nowhere
	// to land even though the node has exactly one image pin waiting for it.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(TEXT(R"JSON(
{ "id": "n", "pins": [
  { "id": "pr", "name": "result",     "dataType": "mesh",  "direction": "output" },
  { "id": "ps", "name": "screenshot", "dataType": "image", "direction": "output" }
] })JSON"));

		const TArray<FUnrealCanvasRunOutputPin> Mapped = FUnrealCanvasRunRequest::MapOutputPins(Node);
		TestEqual(TEXT("two names plus an unambiguous alias for each type"), Mapped.Num(), 4);

		const FUnrealCanvasRunOutputPin* MeshAlias = Mapped.FindByPredicate(
			[](const FUnrealCanvasRunOutputPin& P) { return P.Key == TEXT("mesh"); });
		if (TestNotNull(TEXT("mesh alias exists"), MeshAlias))
		{
			TestEqual(TEXT("mesh alias points at the result pin"), MeshAlias->PinName, FString(TEXT("result")));
		}

		const FUnrealCanvasRunOutputPin* ImageAlias = Mapped.FindByPredicate(
			[](const FUnrealCanvasRunOutputPin& P) { return P.Key == TEXT("image"); });
		if (TestNotNull(TEXT("image alias exists"), ImageAlias))
		{
			TestEqual(TEXT("image alias points at the only image pin"), ImageAlias->PinName, FString(TEXT("screenshot")));
		}
	}

	// A node with no pins array at all: legitimate (a container derives its pins), and must not crash.
	TestEqual(TEXT("pinless node maps to nothing"),
		FUnrealCanvasRunRequest::MapOutputPins(ParseObject(TEXT(R"JSON({ "id": "n" })JSON"))).Num(), 0);
	TestEqual(TEXT("null node maps to nothing"), FUnrealCanvasRunRequest::MapOutputPins(nullptr).Num(), 0);

	return true;
}

// ── Building a request ───────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRunRequestBuildTest, "UnrealCanvas.RunRequest.Build", UnrealCanvasTest::Flags)

bool FUnrealCanvasRunRequestBuildTest::RunTest(const FString&)
{
	using namespace UnrealCanvasRunRequestTest;

	FUnrealCanvasNodeKindManifest Manifest;
	FUnrealCanvasServiceRegistry Registry;
	FUnrealCanvasBoardDoc Doc(MakeShared<FMemoryContainer>(FString(RunFixtureCanvas), TEXT("cnv-fixture")));
	FText Error;

	if (!TestTrue(TEXT("fixture manifest parses"), Manifest.ParseFromJson(RunFixtureManifest, Error))
		|| !TestTrue(TEXT("fixture registry parses"), Registry.ParseFromJson(RunFixtureRegistry, Error))
		|| !TestTrue(TEXT("fixture canvas parses"), Doc.Load(Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	// Unconfigured on purpose: every upstream value in the fixture is recorded in the document's own
	// `_outputValues`, which is the path a canvas takes on a machine whose cache roots are not set up
	// yet. A builder that needed the cache to route anything would fail every one of these.
	const FUnrealCanvasResultCache Cache{};

	// ── The image generator: bundle collapse, misleading apiKey, prompt pin, unroutable pin ──
	{
		FUnrealCanvasRunRequest Request;
		if (!TestTrue(TEXT("img-1 builds"),
			FUnrealCanvasRunRequest::Build(Doc, TEXT("cnv-fixture"), TEXT("img-1"), Manifest, Registry, Cache, FUnrealCanvasExternalInputs::None(), Request, Error)))
		{
			AddError(Error.ToString());
			return false;
		}

		TestEqual(TEXT("schema resolved from the kind's own modelParamKey"), Request.SchemaId, FString(TEXT("fixture-image")));

		// The one that matters most: the schema declares `apiKey: "references"` and its body reads
		// `{{inputs.image}}`. Sending `references` is accepted, ignored, and unbillable to debug.
		TestEqual(TEXT("reference set goes under the key the BODY reads, not the declared apiKey"),
			DescribeInput(Request.Inputs, TEXT("image")),
			FString(TEXT("[C:/store/blobs/aa/source-a.png, C:/store/blobs/bb/source-b.png]")));
		TestEqual(TEXT("nothing is sent under the declared apiKey"),
			DescribeInput(Request.Inputs, TEXT("references")), FString(TEXT("<absent>")));

		// `Image 1`/`Image 2` match no schema pin by name; they reach the variadic slot by type, in
		// document order, which is the ordering the whole bundle contract rests on.
		TestEqual(TEXT("exactly one input key"), Request.Inputs->Values.Num(), 1);

		if (TestTrue(TEXT("params present"), Request.Params.IsValid()))
		{
			TestEqual(TEXT("modelId stamped from the schema"),
				Request.Params->GetStringField(TEXT("modelId")), FString(TEXT("fixture-image")));
			TestEqual(TEXT("prompt taken from the wired text node, not the empty param"),
				Request.Params->GetStringField(TEXT("prompt")), FString(TEXT("a hedgehog wearing a monocle")));
			TestEqual(TEXT("node param overrides the schema default"),
				Request.Params->GetStringField(TEXT("aspectRatio")), FString(TEXT("16:9")));
			TestEqual(TEXT("schema default survives where the node says nothing"),
				(int32)Request.Params->GetNumberField(TEXT("steps")), 20);
			TestFalse(TEXT("editor-only params are not forwarded"),
				Request.Params->HasField(TEXT("bundlePorts")));
		}

		// The video pin is wired and the schema takes no video. Reported, because the alternative is
		// a generation that quietly ignores it. Note it is refused for the RIGHT reason: routing runs
		// before resolution, so this is "the model takes no video", not "the upstream has no result".
		if (TestEqual(TEXT("one pin could not be routed"), Request.UnmappedPins.Num(), 1))
		{
			TestEqual(TEXT("and it is the video pin"), Request.UnmappedPins[0].PinName, FString(TEXT("Video Ref")));
			TestTrue(TEXT("refused for taking no video, not for an unresolved upstream"),
				Request.UnmappedPins[0].Reason.Contains(TEXT("video")));
			AddInfo(FString::Printf(TEXT("Unroutable pin reported as: %s"), *Request.UnmappedPins[0].Reason));
		}

		// The mapping the CLIENT applies to an execution's `outputs` once it has them; nothing on the
		// wire carries it, because there is no route that would take it.
		TestEqual(TEXT("both output pins mapped"), Request.OutputPins.Num(), 2);
		TestEqual(TEXT("the first output pin carries its name"), Request.OutputPins[0].PinName, FString(TEXT("image")));
		TestEqual(TEXT("the first output pin carries its id"), Request.OutputPins[0].PinId, FString(TEXT("p-out")));

		// The execute body, in the shape the route wants. snake_case here and camelCase in the result
		// document is not an inconsistency to tidy up -- they are different contracts.
		const TSharedRef<FJsonObject> Execute = Request.ToExecuteJson(TEXT("exec-1"));
		TestEqual(TEXT("execute body names the schema"), Execute->GetStringField(TEXT("schema_id")), FString(TEXT("fixture-image")));
		TestEqual(TEXT("execute body carries the client-minted execution id"),
			Execute->GetStringField(TEXT("execution_id")), FString(TEXT("exec-1")));
		TestEqual(TEXT("execute body carries the canvas"), Execute->GetStringField(TEXT("canvas_id")), FString(TEXT("cnv-fixture")));
		TestEqual(TEXT("execute body carries the node"), Execute->GetStringField(TEXT("node_id")), FString(TEXT("img-1")));
		TestFalse(TEXT("fingerprint is not empty"), Execute->GetStringField(TEXT("fingerprint")).IsEmpty());

		AddInfo(FString::Printf(TEXT("execute body: %s"),
			*FUnrealCanvasRunRequest::ToCompactString(Execute)));

		// Fingerprint stability is the whole of attach-on-reopen: a re-issued request that hashes
		// differently starts a second generation instead of re-attaching to the running one.
		FUnrealCanvasRunRequest Again;
		FText Ignored;
		FUnrealCanvasRunRequest::Build(Doc, TEXT("cnv-fixture"), TEXT("img-1"), Manifest, Registry, Cache, FUnrealCanvasExternalInputs::None(), Again, Ignored);
		TestEqual(TEXT("the same request fingerprints the same way twice"), Again.Fingerprint, Request.Fingerprint);

		// And it stays stable across the recovery marker, which is a param on the node and carries a
		// fresh GUID every run. The builder forwards only DECLARED spec keys, so it cannot reach either
		// the fingerprint or the provider -- but that is a property of one `SpecKeys` test twenty lines
		// away in another file, and if it ever stopped holding, the symptom would be attach-on-reopen
		// quietly re-dispatching every run instead of adopting it. Asserted here, against the real
		// marker writer, rather than assumed.
		UnrealCanvasPendingExecutions::FEntry Marker;
		Marker.ExecutionId = TEXT("4be3c0d2-0000-4000-8000-000000000001");
		Marker.Fingerprint = Request.Fingerprint;
		Marker.InnerNodeId = TEXT("img-1");
		if (TestTrue(TEXT("the marker lands on the node"),
			UnrealCanvasPendingExecutions::Record(Doc, TEXT("img-1"), Marker)))
		{
			FUnrealCanvasRunRequest Marked;
			FUnrealCanvasRunRequest::Build(Doc, TEXT("cnv-fixture"), TEXT("img-1"), Manifest, Registry, Cache, FUnrealCanvasExternalInputs::None(), Marked, Ignored);
			TestEqual(TEXT("a pending-execution marker does not change the fingerprint"),
				Marked.Fingerprint, Request.Fingerprint);
			TestFalse(TEXT("and the marker is never forwarded to the provider"),
				Marked.Params.IsValid() && Marked.Params->HasField(UnrealCanvasPendingExecutions::ParamKey));

			UnrealCanvasPendingExecutions::Clear(Doc, TEXT("img-1"), Marker.ExecutionId);
		}
	}

	// ── The rigger: a schema that declares no inputs at all ──
	{
		FUnrealCanvasRunRequest Request;
		if (TestTrue(TEXT("rig-1 builds"),
			FUnrealCanvasRunRequest::Build(Doc, TEXT("cnv-fixture"), TEXT("rig-1"), Manifest, Registry, Cache, FUnrealCanvasExternalInputs::None(), Request, Error)))
		{
			// `fixture-rig` declares no pins, no image slots and no metadata; the ONLY statement it
			// makes about its input is `{{inputs.mesh}}` inside its body. Reading that is the
			// difference between rigging the mesh and rigging nothing.
			TestEqual(TEXT("mesh routed from the body template alone"),
				DescribeInput(Request.Inputs, TEXT("mesh")), FString(TEXT("C:/store/blobs/cc/thing.glb")));
			TestEqual(TEXT("nothing else was invented"), Request.Inputs->Values.Num(), 1);
			TestEqual(TEXT("no pin left unrouted"), Request.UnmappedPins.Num(), 0);
		}
		else
		{
			AddError(Error.ToString());
		}
	}

	// ── Refusals, each with a reason a user could act on ──
	{
		FUnrealCanvasRunRequest Request;
		FText Reason;

		// `llm` has no serviceCategory and no modelParamKey in the real manifest either. Guessing a
		// route for it is how a client ships a feature that fails only in production.
		TestFalse(TEXT("a kind with no service category is refused"),
			FUnrealCanvasRunRequest::Build(Doc, TEXT("cnv-fixture"), TEXT("llm-1"), Manifest, Registry, Cache, FUnrealCanvasExternalInputs::None(), Request, Reason));
		TestFalse(TEXT("and says why"), Reason.IsEmpty());
		AddInfo(FString::Printf(TEXT("llm refusal reads: %s"), *Reason.ToString()));

		TestFalse(TEXT("an unknown node is refused"),
			FUnrealCanvasRunRequest::Build(Doc, TEXT("cnv-fixture"), TEXT("no-such-node"), Manifest, Registry, Cache, FUnrealCanvasExternalInputs::None(), Request, Reason));
		TestFalse(TEXT("and says why"), Reason.IsEmpty());

		// An image pin wired to a node with no result: a HARD failure, because dispatching without it
		// produces a plausible picture from the prompt and looks like it worked.
		TestFalse(TEXT("an unresolvable media input is refused rather than dropped"),
			FUnrealCanvasRunRequest::Build(Doc, TEXT("cnv-fixture"), TEXT("img-empty"), Manifest, Registry, Cache, FUnrealCanvasExternalInputs::None(), Request, Reason));
		AddInfo(FString::Printf(TEXT("unresolved-input refusal reads: %s"), *Reason.ToString()));
	}

	return true;
}

// ── A pin's own value, and the paste bake behind it ──────────────────────────

namespace UnrealCanvasRunRequestTest
{
	/**
	 * The three-way precedence for one input pin: **wire, then `pins[].value`, then the paste bake.**
	 *
	 * Every node here is drawn from a shape the reference corpus actually holds. 41 imageGenerator
	 * nodes keep their prompt on `pins[].value` with no `params.prompt` at all and 14 keep their
	 * reference set on an unwired `Image[]` receptacle -- so a builder that reads wires only sends
	 * those to the provider with an empty prompt and no references, which the provider answers
	 * successfully. That is the defect these nodes exist to hold shut, and it is invisible in a result:
	 * the picture comes back, it is just not the picture the document asked for.
	 *
	 * `dup-prompt` carries TWO pins named `prompt`, which is an invariant violation real documents
	 * exhibit (a stale `imageSlots` pinId makes a reconciler mint a second positional pin). The wired
	 * one has to win, or a value the user never connected reaches the provider.
	 */
	const TCHAR* const PinValueCanvas = TEXT(R"JSON(
{
  "id": "cnv-pinvalue",
  "name": "Pin values",
  "nodes": [
    {
      "id": "txt-1", "kind": "textInput", "name": "Prompt", "x": 0, "y": 0,
      "params": { "text": "a hedgehog wearing a monocle" },
      "pins": [ { "id": "p-txt-out", "name": "text", "dataType": "text", "direction": "output" } ]
    },
    {
      "id": "pin-prompt", "kind": "imageGenerator", "name": "Typed on the pin", "x": 400, "y": 0,
      "params": { "modelId": "fixture-image", "bundlePorts": { "Image[]": { "strategy": "bound" } } },
      "pins": [
        { "id": "p-pp-prompt", "name": "prompt", "dataType": "text", "direction": "input",
          "value": "a lighthouse in fog" },
        { "id": "p-pp-refs", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true,
          "value": [ "C:/store/blobs/aa/ref-one.png", "C:/store/blobs/bb/ref-two.png" ] },
        { "id": "p-pp-out", "name": "image", "dataType": "image", "direction": "output" }
      ]
    },
    {
      "id": "dup-prompt", "kind": "imageGenerator", "name": "Duplicate pin name", "x": 400, "y": 200,
      "params": { "modelId": "fixture-image" },
      "pins": [
        { "id": "p-dp-wired",   "name": "prompt", "dataType": "text", "direction": "input" },
        { "id": "p-dp-unwired", "name": "prompt", "dataType": "text", "direction": "input",
          "value": "this value must lose to the wire" },
        { "id": "p-dp-out", "name": "image", "dataType": "image", "direction": "output" }
      ]
    },
    {
      "id": "baked", "kind": "imageGenerator", "name": "Pasted", "x": 400, "y": 400,
      "params": {
        "modelId": "fixture-image",
        "_severedInputs": {
          "prompt":  { "value": "the prompt it was pasted with" },
          "Image 1": { "value": "C:/store/blobs/cc/pasted-ref.png", "token": "sha-1234" }
        }
      },
      "pins": [
        { "id": "p-bk-prompt", "name": "prompt",  "dataType": "text",  "direction": "input" },
        { "id": "p-bk-ref",    "name": "Image 1", "dataType": "image", "direction": "input" },
        { "id": "p-bk-out",    "name": "image",   "dataType": "image", "direction": "output" }
      ]
    },
    {
      "id": "pin-over-bake", "kind": "imageGenerator", "name": "Overridden paste", "x": 400, "y": 600,
      "params": {
        "modelId": "fixture-image",
        "_severedInputs": { "prompt": { "value": "what the paste remembered" } }
      },
      "pins": [
        { "id": "p-ob-prompt", "name": "prompt", "dataType": "text", "direction": "input",
          "value": "what the user typed afterwards" },
        { "id": "p-ob-out", "name": "image", "dataType": "image", "direction": "output" }
      ]
    },
    {
      "id": "wrong-family", "kind": "imageGenerator", "name": "Stale value", "x": 400, "y": 800,
      "params": { "modelId": "fixture-image" },
      "pins": [
        { "id": "p-wf-ref", "name": "Image 1", "dataType": "image", "direction": "input",
          "value": "C:/store/blobs/dd/clip.mp4" },
        { "id": "p-wf-out", "name": "image", "dataType": "image", "direction": "output" }
      ]
    },
    {
      "id": "overflow", "kind": "imageGenerator", "name": "Too many references", "x": 400, "y": 1000,
      "params": { "modelId": "fixture-image", "bundlePorts": { "Image[]": { "strategy": "bound" } } },
      "pins": [
        { "id": "p-of-refs", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true,
          "value": [ "C:/store/blobs/01/a.png", "C:/store/blobs/02/b.png", "C:/store/blobs/03/c.png",
                     "C:/store/blobs/04/d.png", "C:/store/blobs/05/e.png" ] },
        { "id": "p-of-out", "name": "image", "dataType": "image", "direction": "output" }
      ]
    },
    {
      "id": "blank-pin", "kind": "imageGenerator", "name": "Empty pin value", "x": 400, "y": 1200,
      "params": { "modelId": "fixture-image" },
      "pins": [
        { "id": "p-bp-prompt", "name": "prompt", "dataType": "text", "direction": "input", "value": "" },
        { "id": "p-bp-refs",   "name": "Image[]", "dataType": "image", "direction": "input",
          "bundle": true, "value": [] },
        { "id": "p-bp-out", "name": "image", "dataType": "image", "direction": "output" }
      ]
    }
  ],
  "edges": [
    { "id": "e1", "sourceNodeId": "txt-1", "sourcePinId": "p-txt-out",
      "targetNodeId": "dup-prompt", "targetPinId": "p-dp-wired" }
  ]
}
)JSON");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRunRequestPinValuesTest, "UnrealCanvas.RunRequest.PinValues", UnrealCanvasTest::Flags)

bool FUnrealCanvasRunRequestPinValuesTest::RunTest(const FString&)
{
	using namespace UnrealCanvasRunRequestTest;

	FUnrealCanvasNodeKindManifest Manifest;
	FUnrealCanvasServiceRegistry Registry;
	FUnrealCanvasBoardDoc Doc(MakeShared<FMemoryContainer>(FString(PinValueCanvas), TEXT("cnv-pinvalue")));
	FText Error;

	if (!TestTrue(TEXT("fixture manifest parses"), Manifest.ParseFromJson(RunFixtureManifest, Error))
		|| !TestTrue(TEXT("fixture registry parses"), Registry.ParseFromJson(RunFixtureRegistry, Error))
		|| !TestTrue(TEXT("pin-value canvas parses"), Doc.Load(Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	const FUnrealCanvasResultCache Cache{};

	auto BuildNode = [this, &Doc, &Manifest, &Registry, &Cache](const TCHAR* NodeId, FUnrealCanvasRunRequest& Out, FText& Reason)
	{
		return FUnrealCanvasRunRequest::Build(
			Doc, TEXT("cnv-pinvalue"), NodeId, Manifest, Registry, Cache,
			FUnrealCanvasExternalInputs::None(), Out, Reason);
	};

	// ── The corpus's commonest unwired shape: prompt AND reference set on the pins ──
	{
		FUnrealCanvasRunRequest Request;
		if (TestTrue(TEXT("a node whose only inputs are pin values builds"), BuildNode(TEXT("pin-prompt"), Request, Error)))
		{
			TestEqual(TEXT("the prompt comes off the pin, with no params.prompt anywhere on the node"),
				Request.Params->GetStringField(TEXT("prompt")), FString(TEXT("a lighthouse in fog")));

			// The receptacle's own array, in order, under the key the BODY reads -- indistinguishable
			// from the same references arriving down a feeder's wire, which is the point.
			TestEqual(TEXT("an unwired bundle receptacle delivers its whole recorded array"),
				DescribeInput(Request.Inputs, TEXT("image")),
				FString(TEXT("[C:/store/blobs/aa/ref-one.png, C:/store/blobs/bb/ref-two.png]")));
			TestEqual(TEXT("nothing was left unrouted"), Request.UnmappedPins.Num(), 0);
		}
		else
		{
			AddError(Error.ToString());
		}
	}

	// ── A wire outranks an unwired pin of the same name ──
	{
		FUnrealCanvasRunRequest Request;
		if (TestTrue(TEXT("a node with duplicate pin names builds"), BuildNode(TEXT("dup-prompt"), Request, Error)))
		{
			TestEqual(TEXT("the WIRED prompt wins over the unwired namesake's value"),
				Request.Params->GetStringField(TEXT("prompt")), FString(TEXT("a hedgehog wearing a monocle")));
		}
		else
		{
			AddError(Error.ToString());
		}
	}

	// ── The paste bake, for pins whose feeding wire the copy dropped ──
	{
		FUnrealCanvasRunRequest Request;
		if (TestTrue(TEXT("a pasted node builds from its bake"), BuildNode(TEXT("baked"), Request, Error)))
		{
			TestEqual(TEXT("the baked prompt reaches the request"),
				Request.Params->GetStringField(TEXT("prompt")), FString(TEXT("the prompt it was pasted with")));
			TestEqual(TEXT("the baked reference reaches the request"),
				DescribeInput(Request.Inputs, TEXT("image")),
				FString(TEXT("[C:/store/blobs/cc/pasted-ref.png]")));
		}
		else
		{
			AddError(Error.ToString());
		}
	}

	// ── …but only below the pin's own value, which is a deliberate override ──
	{
		FUnrealCanvasRunRequest Request;
		if (TestTrue(TEXT("pin value over bake builds"), BuildNode(TEXT("pin-over-bake"), Request, Error)))
		{
			TestEqual(TEXT("a value on the pin outranks what the paste remembered"),
				Request.Params->GetStringField(TEXT("prompt")), FString(TEXT("what the user typed afterwards")));
		}
		else
		{
			AddError(Error.ToString());
		}
	}

	// ── A recorded value of the wrong family is a refusal, not a silent omission ──
	{
		FUnrealCanvasRunRequest Request;
		FText Reason;
		TestFalse(TEXT("a video path left on an image pin is refused"),
			BuildNode(TEXT("wrong-family"), Request, Reason));
		if (TestFalse(TEXT("and says which pin"), Reason.IsEmpty()))
		{
			TestTrue(TEXT("the refusal names the pin"), Reason.ToString().Contains(TEXT("Image 1")));
			AddInfo(FString::Printf(TEXT("stale pin-value refusal reads: %s"), *Reason.ToString()));
		}
	}

	// ── More references than the model takes: fill it, then say what was left over ──
	{
		FUnrealCanvasRunRequest Request;
		if (TestTrue(TEXT("an over-full receptacle still builds"), BuildNode(TEXT("overflow"), Request, Error)))
		{
			// `fixture-image` declares `variadic.max: 4`. The fifth has nowhere to go, and the run
			// proceeding with four is right -- refusing would make a slightly-too-long reference list
			// unrunnable -- but it may not proceed SILENTLY.
			TestEqual(TEXT("the schema's capacity is respected, not overfilled"),
				DescribeInput(Request.Inputs, TEXT("image")),
				FString(TEXT("[C:/store/blobs/01/a.png, C:/store/blobs/02/b.png, ")
					TEXT("C:/store/blobs/03/c.png, C:/store/blobs/04/d.png]")));
			if (TestEqual(TEXT("the overflow is reported once, not once per dropped value"),
				Request.UnmappedPins.Num(), 1))
			{
				TestEqual(TEXT("against the receptacle pin"), Request.UnmappedPins[0].PinName, FString(TEXT("Image[]")));
				AddInfo(FString::Printf(TEXT("overflow reported as: %s"), *Request.UnmappedPins[0].Reason));
			}
		}
		else
		{
			AddError(Error.ToString());
		}
	}

	// ── An empty value is not a value ──
	{
		FUnrealCanvasRunRequest Request;
		if (TestTrue(TEXT("blank pin values build"), BuildNode(TEXT("blank-pin"), Request, Error)))
		{
			// The distinction that keeps a blank pin from becoming a hard failure: a pin holding "" or
			// [] has nothing to say, so it is never collected, and the schema's own default stands.
			TestEqual(TEXT("an empty string prompt stays empty rather than refusing the run"),
				Request.Params->GetStringField(TEXT("prompt")), FString());
			TestEqual(TEXT("an empty receptacle sends no reference key at all"),
				DescribeInput(Request.Inputs, TEXT("image")), FString(TEXT("<absent>")));
			TestEqual(TEXT("and reports nothing unrouted"), Request.UnmappedPins.Num(), 0);
		}
		else
		{
			AddError(Error.ToString());
		}
	}

	return true;
}

// ── What the body template reads and the request has to supply ────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRunRequestTemplateFieldsTest, "UnrealCanvas.RunRequest.TemplateFields", UnrealCanvasTest::Flags)

bool FUnrealCanvasRunRequestTemplateFieldsTest::RunTest(const FString&)
{
	using namespace UnrealCanvasRunRequestTest;

	// The defect class: a placeholder the request does not supply renders as JSON **null** and the null
	// goes to the provider (`services/template.rs:187` -- `unwrap_or(Value::Null)`). Nothing on this
	// side fails, so the two outcomes are a provider error naming a field no Unreal Canvas code mentions, or a
	// provider that accepts the null and ignores the setting. The first cost a live run to diagnose;
	// the second is indistinguishable from success.
	//
	// This is the test for the one real instance found that way -- `duration_seconds` on GenMedia Veo,
	// reading `{{params.durationStr}}`, a name no schema declares and nothing here produced -- and for
	// the audit that now names the whole class before dispatch.
	FUnrealCanvasNodeKindManifest Manifest;
	FUnrealCanvasServiceRegistry Registry;
	FUnrealCanvasBoardDoc Doc(MakeShared<FMemoryContainer>(FString(RunFixtureCanvas), TEXT("cnv-fixture")));
	FText Error;

	if (!TestTrue(TEXT("fixture manifest parses"), Manifest.ParseFromJson(RunFixtureManifest, Error))
		|| !TestTrue(TEXT("fixture registry parses"), Registry.ParseFromJson(RunFixtureRegistry, Error))
		|| !TestTrue(TEXT("fixture canvas parses"), Doc.Load(Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	const FUnrealCanvasResultCache Cache{};

	/** The duration pair as one string, so an assertion reads in one line. Types included: this whole
	 *  fix is about which of the two is a JSON number and which is a JSON string. */
	auto DescribeDuration = [](const TSharedPtr<FJsonObject>& Params) -> FString
	{
		if (!Params.IsValid())
		{
			return TEXT("<no params>");
		}
		auto Describe = [&Params](const TCHAR* Key) -> FString
		{
			const TSharedPtr<FJsonValue> Value = Params->TryGetField(Key);
			if (!Value.IsValid())
			{
				return TEXT("<absent>");
			}
			switch (Value->Type)
			{
			case EJson::Number: return FString::Printf(TEXT("num:%g"), Value->AsNumber());
			case EJson::String: return FString::Printf(TEXT("str:%s"), *Value->AsString());
			default:            return TEXT("<other type>");
			}
		};
		return FString::Printf(TEXT("%s / %s"), *Describe(TEXT("duration")), *Describe(TEXT("durationStr")));
	};

	auto BuildNode = [&](const TCHAR* NodeId, FUnrealCanvasRunRequest& OutRequest) -> bool
	{
		FText Reason;
		const bool bBuilt = FUnrealCanvasRunRequest::Build(
			Doc, TEXT("cnv-fixture"), NodeId, Manifest, Registry, Cache, FUnrealCanvasExternalInputs::None(), OutRequest, Reason);
		if (!bBuilt)
		{
			AddError(FString::Printf(TEXT("%s should build: %s"), NodeId, *Reason.ToString()));
		}
		return bBuilt;
	};

	// ── The duration axis, on the wire under both names ──
	{
		FUnrealCanvasRunRequest Request;
		if (BuildNode(TEXT("vid-default"), Request))
		{
			// The axis default is `"5s"`. The string form keeps the suffix, because it IS the provider's
			// enum value -- three live axes spell their values `5s`/`9s`/`10s` and a normalised `5` is
			// not in the enum. The numeric form parses the leading digits out, as the web's parseInt does.
			TestEqual(TEXT("an unset duration takes the axis default, as a number AND the authored string"),
				DescribeDuration(Request.Params), FString(TEXT("num:5 / str:5s")));
			// Scoped to the params half deliberately. `vid-default` wires nothing, so `fixture-video`'s
			// unguarded `{{inputs.image}}`/`{{inputs.references}}` ARE unsupplied here -- correctly, and
			// they are the same two the bare-schema assertion below expects by name. The claim worth
			// making is about the params: nothing is left for the renderer to null out, where before the
			// fix there was exactly one thing, `durationStr`.
			const TArray<FString> ParamsOnly = Request.UnsuppliedTemplateFields.FilterByPredicate(
				[](const FString& Field) { return Field.StartsWith(TEXT("params."), ESearchCase::CaseSensitive); });
			TestEqual(TEXT("...and no param placeholder is left for the renderer to null out"),
				FString::Join(ParamsOnly, TEXT(", ")), FString());
		}

		if (BuildNode(TEXT("vid-picked"), Request))
		{
			TestEqual(TEXT("a picked '10s' parses to 10 and stays '10s' on the string side"),
				DescribeDuration(Request.Params), FString(TEXT("num:10 / str:10s")));
		}

		if (BuildNode(TEXT("vid-numeric"), Request))
		{
			// A schema may declare `duration` itself as a number spec rather than taking the axis. Both
			// names still have to come out, or the same schema breaks depending on how it declared it.
			TestEqual(TEXT("a numeric duration keeps its number and gains the string"),
				DescribeDuration(Request.Params), FString(TEXT("num:8 / str:8")));
		}

		// The negative that makes the above mean something: a non-video schema must NOT grow a duration.
		// Inventing one would put it in the fingerprint of every image and mesh run on the canvas.
		if (BuildNode(TEXT("img-1"), Request))
		{
			TestEqual(TEXT("an image request has no duration at all"),
				DescribeDuration(Request.Params), FString(TEXT("<absent> / <absent>")));
		}
	}

	// ── The aspect-ratio sentinel ──
	{
		// `fixture-image` is an image generator with an image pin, so the registry defaults it to the
		// `match` sentinel -- nobody chose that, and a node that has never had its aspect touched is
		// the common case. The sentinel is Unreal Canvas's, not a provider's: sending it earns a 400 naming
		// every ratio the model DOES accept, which reads as the model being broken.
		const FUnrealCanvasServiceSchema* Image = Registry.FindService(TEXT("fixture-image"));
		if (!TestNotNull(TEXT("fixture-image is in the registry"), Image))
		{
			return false;
		}
		const TArray<FUnrealCanvasParamSpec> ImageSpecs = Image->GetEffectiveParams();
		const FUnrealCanvasParamSpec* Aspect = ImageSpecs.FindByPredicate(
			[](const FUnrealCanvasParamSpec& Spec) { return Spec.Key == TEXT("aspectRatio"); });
		if (!TestNotNull(TEXT("fixture-image declares an aspect ratio"), Aspect))
		{
			return false;
		}
		TestTrue(TEXT("the registry really did default this schema to the sentinel"),
			Aspect->Default.IsValid() && Aspect->Default->AsString() == UnrealCanvasAspectRatio::MatchInput);

		TestEqual(TEXT("...and the wire params carry a ratio the provider advertises instead"),
			FUnrealCanvasRunRequest::BuildDefaultWireParams(*Image)->GetStringField(TEXT("aspectRatio")),
			FString(TEXT("1:1")));

		// A chosen ratio is never second-guessed. `img-1` picks 16:9 and the assertion above on the
		// built request already covers it; this is the same claim made through the default path, so a
		// resolver that started rewriting concrete values could not pass both.
		TSharedRef<FJsonObject> Chosen = MakeShared<FJsonObject>();
		Chosen->SetStringField(TEXT("aspectRatio"), TEXT("16:9"));
		TestEqual(TEXT("a chosen ratio survives resolution untouched"),
			FUnrealCanvasRunRequest::BuildWireParams(*Image, Chosen, FString())->GetStringField(TEXT("aspectRatio")),
			FString(TEXT("16:9")));

		// With a reference going out, the sentinel matches it: a wide picture asks for the wide ratio,
		// read off the first image slot exactly as the request will send it.
		const TArray<FUnrealCanvasSchemaInput> ImageSlots = FUnrealCanvasRunRequest::BuildSchemaInputs(*Image);
		const FUnrealCanvasSchemaInput* ImageSlot = ImageSlots.FindByPredicate(
			[](const FUnrealCanvasSchemaInput& Slot) { return Slot.DataType == FName("image"); });
		const FString WidePath = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("UnrealCanvasRunRequest"), TEXT("wide.png"));
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(WidePath), /*Tree*/ true);
		FImage Wide(160, 90, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		FMemory::Memzero(Wide.RawData.GetData(), Wide.RawData.Num());
		TArray64<uint8> WidePng;
		IImageWrapperModule& ImageWrapper = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		if (TestNotNull(TEXT("fixture-image has an image slot"), ImageSlot)
			&& TestTrue(TEXT("the wide reference is written"),
				ImageWrapper.CompressImage(WidePng, EImageFormat::PNG, Wide) && FFileHelper::SaveArrayToFile(WidePng, *WidePath)))
		{
			TSharedRef<FJsonObject> Inputs = MakeShared<FJsonObject>();
			Inputs->SetArrayField(ImageSlot->WireKey, TArray<TSharedPtr<FJsonValue>>{ MakeShared<FJsonValueString>(WidePath) });
			TestEqual(TEXT("a wide reference sends the wide ratio"),
				FUnrealCanvasRunRequest::BuildWireParams(*Image, nullptr, FString(), Inputs)->GetStringField(TEXT("aspectRatio")),
				FString(TEXT("16:9")));
			IFileManager::Get().Delete(*WidePath);
		}
	}

	// ── The audit itself ──
	{
		FUnrealCanvasRunRequest Request;
		if (BuildNode(TEXT("rig-1"), Request))
		{
			// `fixture-rig` declares no pins and its body reads `{{inputs.mesh}}`; `model_skintokens` in
			// the live registry does exactly this. Here a mesh IS wired, so the request supplies it and
			// the audit must stay quiet -- an audit that fired on a working request would be turned off.
			TestEqual(TEXT("a request that supplies an undeclared-but-read input reports nothing"),
				FString::Join(Request.UnsuppliedTemplateFields, TEXT(", ")), FString());
		}

		const FUnrealCanvasServiceSchema* Rig = Registry.FindService(TEXT("fixture-rig"));
		const FUnrealCanvasServiceSchema* Video = Registry.FindService(TEXT("fixture-video"));
		if (!TestNotNull(TEXT("fixture-rig is in the registry"), Rig)
			|| !TestNotNull(TEXT("fixture-video is in the registry"), Video))
		{
			return false;
		}

		// Same schema, nothing wired: now the read-but-undeclared input is missing and has to be named.
		// This is the shape of every "the provider ignored my mesh" report.
		const TArray<FString> RigBare = FUnrealCanvasRunRequest::FindUnsuppliedTemplateFields(
			*Rig, FUnrealCanvasRunRequest::BuildDefaultWireParams(*Rig), MakeShared<FJsonObject>());
		TestEqual(TEXT("an unwired mesh the body reads is named, scope and all"),
			FString::Join(RigBare, TEXT(", ")), FString(TEXT("inputs.mesh")));

		// The guard clause. `seed` sits inside `{ "$if": …, "value": … }`, the engine's one conditional,
		// which DROPS its key rather than nulling it -- so it is optional by construction and reporting
		// it would bury the real findings in noise. `image`/`references` are unguarded and absent, so
		// they are reported; `durationStr` is not, because the fix above supplies it.
		const TArray<FString> VideoBare = FUnrealCanvasRunRequest::FindUnsuppliedTemplateFields(
			*Video, FUnrealCanvasRunRequest::BuildDefaultWireParams(*Video), MakeShared<FJsonObject>());
		TestEqual(TEXT("unguarded placeholders are named and the $if-guarded seed is not"),
			FString::Join(VideoBare, TEXT(", ")), FString(TEXT("inputs.image, inputs.references")));

		// Null is absent, not present: a param explicitly set to null supplies nothing, which is exactly
		// what the renderer does with a missing one.
		TSharedRef<FJsonObject> Nulled = FUnrealCanvasRunRequest::BuildDefaultWireParams(*Video);
		Nulled->SetField(TEXT("durationStr"), MakeShared<FJsonValueNull>());
		const TArray<FString> WithNull = FUnrealCanvasRunRequest::FindUnsuppliedTemplateFields(*Video, Nulled, MakeShared<FJsonObject>());
		TestTrue(TEXT("a param set to null counts as unsupplied"), WithNull.Contains(TEXT("params.durationStr")));

		// Negative test on the walker itself, so this suite can fail: a schema with no transport at all
		// reports nothing rather than crashing, and one whose body reads a param nobody stamps reports it.
		FUnrealCanvasServiceRegistry Probe;
		if (TestTrue(TEXT("probe registry parses"), Probe.ParseFromJson(TEXT(R"JSON(
{ "services": {
    "probe": { "id": "probe", "category": "image-generator", "label": "Probe", "provider": "p",
      "transport": { "kind": "rest-poll", "submit": {
        "url": "https://example.invalid/{{params.modelId}}",
        "body": { "a": "{{params.neverStamped}}", "b": "{{params.prompt}}",
                  "c": [ "{{params.alsoNever}}", { "$if": "{{params.q}}", "value": "{{params.q}}" } ],
                  "d": "prefix {{params.neverStamped}} and {{inputs.two}} in one string" } } } },
    "bodiless": { "id": "bodiless", "category": "image-generator", "label": "Bodiless", "provider": "p" }
} })JSON"), Error)))
		{
			const FUnrealCanvasServiceSchema* ProbeSchema = Probe.FindService(TEXT("probe"));
			const FUnrealCanvasServiceSchema* Bodiless = Probe.FindService(TEXT("bodiless"));
			if (TestNotNull(TEXT("probe schema parsed"), ProbeSchema) && TestNotNull(TEXT("bodiless schema parsed"), Bodiless))
			{
				const TArray<FString> Found = FUnrealCanvasRunRequest::FindUnsuppliedTemplateFields(
					*ProbeSchema, FUnrealCanvasRunRequest::BuildDefaultWireParams(*ProbeSchema), MakeShared<FJsonObject>());
				// Sorted, deduplicated, both scopes, arrays and mid-string placeholders walked, the url
				// included (Scenario interpolates the model into its path), `prompt`/`modelId` never
				// reported because they are always stamped, and `q` never reported because it is guarded.
				TestEqual(TEXT("the walker finds every unguarded placeholder and only those"),
					FString::Join(Found, TEXT(", ")),
					FString(TEXT("params.alsoNever, params.neverStamped, inputs.two")));

				TestEqual(TEXT("a schema with no transport reports nothing"),
					FUnrealCanvasRunRequest::FindUnsuppliedTemplateFields(
						*Bodiless, FUnrealCanvasRunRequest::BuildDefaultWireParams(*Bodiless), MakeShared<FJsonObject>()).Num(), 0);
			}
		}
	}

	return true;
}

// ── Every schema in the live registry ────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRunRequestLiveTemplateSweepTest, "UnrealCanvas.RunRequest.LiveTemplateSweep", UnrealCanvasTest::Flags)

bool FUnrealCanvasRunRequestLiveTemplateSweepTest::RunTest(const FString&)
{
	// The number the fixture cannot give: across the whole live catalogue, which models would Slate
	// dispatch with a null in the body? Asked of a request carrying schema defaults and no wired inputs,
	// so an `inputs.*` finding is expected noise and a `params.*` finding is a gap in this client --
	// there is no node the user could build that would supply a param name nothing here stamps.
	FUnrealCanvasServerClient& Client = FUnrealCanvasServerClient::Get();
	const FUnrealCanvasResponse Response = Client.GetJsonBlocking(TEXT("/api/services/registry"), 15.f);

	if (Response.Error == EUnrealCanvasRequestError::Unreachable)
	{
		AddInfo(FString::Printf(
			TEXT("SKIP: no server at %s. Start one (npm run dev:server) or set UNREALCANVAS_SERVER_URL / -UnrealCanvasServerUrl=."),
			*Client.GetBaseUrl()));
		return true;
	}
	if (!TestTrue(TEXT("GET /api/services/registry succeeded"), Response.bSuccess))
	{
		AddError(Response.ErrorText.ToString());
		return false;
	}

	FUnrealCanvasServiceRegistry Registry;
	FText Error;
	if (!TestTrue(TEXT("live registry parses"), Registry.ParseFromJson(Response.Body, Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	TMap<FString, int32> ParamGaps;
	TMap<FString, int32> InputGaps;
	TArray<FString> ParamGapPairs;
	int32 Swept = 0;

	for (const FUnrealCanvasServiceSchema& Schema : Registry.GetAllServices())
	{
		++Swept;
		const TArray<FString> Unsupplied = FUnrealCanvasRunRequest::FindUnsuppliedTemplateFields(
			Schema, FUnrealCanvasRunRequest::BuildDefaultWireParams(Schema), MakeShared<FJsonObject>());

		for (const FString& Field : Unsupplied)
		{
			if (Field.StartsWith(TEXT("params."), ESearchCase::CaseSensitive))
			{
				++ParamGaps.FindOrAdd(Field);
				ParamGapPairs.Add(FString::Printf(TEXT("%s -> %s"), *Schema.Id, *Field));
			}
			else
			{
				++InputGaps.FindOrAdd(Field);
			}
		}
	}

	// A sweep that swept nothing would report a cheerful zero.
	TestTrue(TEXT("the live registry has schemas to sweep"), Swept > 0);

	auto Report = [this](const TCHAR* Title, const TMap<FString, int32>& Tally)
	{
		TArray<FString> Lines;
		for (const TPair<FString, int32>& Pair : Tally)
		{
			Lines.Add(FString::Printf(TEXT("%s x%d"), *Pair.Key, Pair.Value));
		}
		Lines.Sort();
		AddInfo(FString::Printf(TEXT("%s (%d distinct): %s"), Title, Lines.Num(),
			Lines.Num() > 0 ? *FString::Join(Lines, TEXT(", ")) : TEXT("none")));
	};

	AddInfo(FString::Printf(TEXT("Swept %d live schema(s) with default params and no wired inputs."), Swept));
	Report(TEXT("PARAM placeholders no Unreal Canvas code stamps"), ParamGaps);
	Report(TEXT("INPUT placeholders (expected: nothing is wired in this sweep)"), InputGaps);

	// Asserted against a classified golden rather than against zero, because the three surviving gaps are
	// three different things and only one of them was ever this client's to fix. What the equality buys
	// is that a NEW gap fails here -- the `durationStr` class caught before a billed generation instead
	// of by one -- and so does a gap that quietly disappears, which would mean the table has rotted.
	// Each line is a claim someone checked against the web, not a mute:
	//
	//  * `luma-agents-ray-3-2 -> params.apiType`. Not a missing stamp: `apiType` is one output of a
	//    130-line mode machine in `VideoGeneratorAdapter.ts:998-1123` (generate/extend/edit/reframe,
	//    each deriving a different ~20-param set from graph shape and residency facets). Slate has no
	//    port of it, so this schema is undispatchable here rather than under-supplied -- and the fact
	//    that `apiType` alone shows up, while `sourceData`/`aspectRatioOut`/`durationOut` do not, is the
	//    audit working: everything else on that schema is `$if`-guarded and therefore optional.
	//  * the three `-> params.resolution` lines. The WEB sends nothing here either --
	//    `ImageGeneratorAdapter.ts:117` spreads `resolution` only when it is defined, and these three
	//    schemas declare neither a `resolutions` axis nor a `resolution` spec for it to come from. Both
	//    clients put a null on the wire, so this is a defect in the schemas, not a Slate regression.
	ParamGapPairs.Sort();
	TestEqual(TEXT("every live param gap is one of the classified ones"),
		FString::Join(ParamGapPairs, TEXT("\n")),
		FString::Join(TArray<FString>({
			TEXT("luma-agents-ray-3-2 -> params.apiType"),
			TEXT("model_openai-gpt-image-1-5-editing -> params.resolution"),
			TEXT("model_wan-2-7-image-pro -> params.resolution"),
			TEXT("model_xai-grok-imagine-image-pro -> params.resolution"),
		}), TEXT("\n")));

	return true;
}

// ── The real corpus ──────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRunRequestRealCorpusTest, "UnrealCanvas.RunRequest.RealCorpus", UnrealCanvasTest::Flags)

bool FUnrealCanvasRunRequestRealCorpusTest::RunTest(const FString&)
{
	// A fixture proves the rules; the corpus proves they were the right rules. Every service-backed
	// node on this machine gets a request built for it, and the census below is the actual claim
	// being made -- "this many real nodes would dispatch correctly, this many would report, and here
	// is every distinct reason".
	//
	// Three gates, each reporting its own absence rather than passing silently: the canvas corpus,
	// the generated node-kind manifest (git repo, a different VCS on a machine-specific path), and a
	// live registry (the schemas are the half that changes weekly; a checked-in copy would rot).
	const FString StorageRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_STORAGE_ROOT"));
	if (StorageRoot.IsEmpty())
	{
		AddInfo(TEXT("SKIP: set UNREALCANVAS_STORAGE_ROOT to a Unreal Canvas storage root to sweep the real canvas corpus."));
		return true;
	}

	const FString RepoRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_GIT_REPO"));
	FString ManifestJson;
	if (RepoRoot.IsEmpty()
		|| !FFileHelper::LoadFileToString(ManifestJson,
			*FPaths::Combine(RepoRoot, UE::UnrealCanvas::ExternalNames::ServerCrateFolderName, TEXT("src/routes/meta/node-kinds.json"))))
	{
		AddInfo(TEXT("SKIP: set UNREALCANVAS_GIT_REPO to the Unreal Canvas git repo root -- the node-kind manifest names which kinds dispatch."));
		return true;
	}

	FUnrealCanvasNodeKindManifest Manifest;
	FText Error;
	if (!TestTrue(TEXT("the shipping manifest parses"), Manifest.ParseFromJson(ManifestJson, Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	FUnrealCanvasServerClient& Client = FUnrealCanvasServerClient::Get();
	const FUnrealCanvasResponse Response = Client.GetJsonBlocking(TEXT("/api/services/registry"), 20.f);
	if (!Response.bSuccess)
	{
		AddInfo(FString::Printf(TEXT("SKIP: no service registry from %ls (%ls)."),
			*Client.GetBaseUrl(), *Response.ErrorText.ToString()));
		return true;
	}

	FUnrealCanvasServiceRegistry Registry;
	if (!TestTrue(TEXT("the live registry parses"), Registry.ParseFromJson(Response.Body, Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	const FString CanvasDir = FPaths::Combine(StorageRoot, TEXT("canvases"));
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(CanvasDir, TEXT("*.json")), true, false);
	if (Files.Num() == 0)
	{
		AddInfo(FString::Printf(TEXT("SKIP: no canvases found under '%ls'."), *CanvasDir));
		return true;
	}

	struct FSweep
	{
		int32 CanvasesRead = 0, ServiceNodes = 0, Built = 0, WithInputs = 0;
		int32 NotServiceBacked = 0;
		int32 NodesWithUnmapped = 0, OutputEntries = 0;
		TMap<FString, int32> RefusalReasons;
		TMap<FString, int32> UnmappedByPin;
		TMap<FString, int32> WireKeysUsed;
		TSet<FString> SchemasExercised;
	};

	auto ReportTally = [this](const TCHAR* Title, const TMap<FString, int32>& Tally, int32 Limit)
	{
		if (Tally.Num() == 0)
		{
			AddInfo(FString::Printf(TEXT("%ls: none."), Title));
			return;
		}
		TArray<TPair<FString, int32>> Sorted;
		for (const auto& Pair : Tally)
		{
			Sorted.Add(Pair);
		}
		Sorted.Sort([](const TPair<FString, int32>& A, const TPair<FString, int32>& B) { return A.Value > B.Value; });

		AddInfo(FString::Printf(TEXT("%ls: %d distinct."), Title, Sorted.Num()));
		for (int32 Index = 0; Index < FMath::Min(Limit, Sorted.Num()); ++Index)
		{
			AddInfo(FString::Printf(TEXT("   %4d x  %ls"), Sorted[Index].Value, *Sorted[Index].Key));
		}
		if (Sorted.Num() > Limit)
		{
			AddInfo(FString::Printf(TEXT("   ... and %d more."), Sorted.Num() - Limit));
		}
	};

	// The sweep runs TWICE, against the same corpus with two different result caches, because the two
	// answer different questions and only reporting one of them would be misleading either way.
	//
	//  - **Unconfigured** measures what the DOCUMENTS alone can supply. It is fully reproducible on any
	//    machine holding this corpus, and it is the honest floor.
	//  - **Configured** is what the editor actually does, and is the number that predicts a real run.
	//    It depends on which blobs this machine still holds, so it is reported rather than asserted.
	//
	// The gap between them is entirely "upstream has produced nothing this machine can find", which is
	// a refusal by design -- dispatching an image model with its reference silently missing generates
	// something plausible from the prompt and looks like it worked.
	auto Sweep = [&Files, &CanvasDir, &Manifest, &Registry](const FUnrealCanvasResultCache& Cache, FSweep& Out)
	{
	for (const FString& File : Files)
	{
		// Read-only throughout: the container is only ever asked to Load, and nothing in this test
		// calls Save. These are the user's live canvases.
		const FString CanvasId = FPaths::GetBaseFilename(File);
		FUnrealCanvasBoardDoc Doc(MakeShared<FUnrealCanvasBoardFileContainer>(CanvasId, FPaths::Combine(CanvasDir, File)));

		FText LoadError;
		if (!Doc.Load(LoadError))
		{
			continue;
		}
		++Out.CanvasesRead;
		const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
		if (!Doc.GetRoot().IsValid() || !Doc.GetRoot()->TryGetArrayField(TEXT("nodes"), Nodes) || !Nodes)
		{
			continue;
		}

		for (const TSharedPtr<FJsonValue>& Value : *Nodes)
		{
			const TSharedPtr<FJsonObject>* NodeObj = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(NodeObj) || !NodeObj)
			{
				continue;
			}

			FString Kind, NodeId;
			(*NodeObj)->TryGetStringField(TEXT("kind"), Kind);
			(*NodeObj)->TryGetStringField(TEXT("id"), NodeId);

			const FUnrealCanvasNodeKind* KindDef = Manifest.FindKind(FName(*Kind));
			if (!KindDef || KindDef->ServiceCategory.IsNone())
			{
				++Out.NotServiceBacked;
				continue;
			}
			++Out.ServiceNodes;

			FUnrealCanvasRunRequest Request;
			FText Reason;
			if (!FUnrealCanvasRunRequest::Build(Doc, CanvasId, NodeId, Manifest, Registry, Cache, FUnrealCanvasExternalInputs::None(), Request, Reason))
			{
				// Reasons are counted rather than listed: a corpus this size produces the same handful
				// of causes hundreds of times, and the SET of causes is the finding.
				++Out.RefusalReasons.FindOrAdd(Reason.ToString());
				continue;
			}

			++Out.Built;
			Out.SchemasExercised.Add(Request.SchemaId);
			Out.OutputEntries += Request.OutputPins.Num();

			if (Request.Inputs.IsValid() && Request.Inputs->Values.Num() > 0)
			{
				++Out.WithInputs;
				for (const auto& Pair : Request.Inputs->Values)
				{
					++Out.WireKeysUsed.FindOrAdd(FString(*Pair.Key));
				}
			}

			if (Request.UnmappedPins.Num() > 0)
			{
				++Out.NodesWithUnmapped;
				for (const FUnrealCanvasRunUnmappedPin& Pin : Request.UnmappedPins)
				{
					++Out.UnmappedByPin.FindOrAdd(FString::Printf(TEXT("%s (%s) on %s"),
						*Pin.PinName, *Pin.DataType.ToString(), *Request.SchemaId));
				}
			}
		}
	}
	};

	FSweep FromDocuments;
	Sweep(FUnrealCanvasResultCache{}, FromDocuments);

	FUnrealCanvasResultCache Configured;
	Configured.SetRoots({ StorageRoot });
	FSweep FromCache;
	Sweep(Configured, FromCache);

	// A sweep that builds nothing is a sweep that proved nothing, and would otherwise report a
	// cheerful zero-failure pass.
	TestTrue(TEXT("the corpus contains service-backed nodes to build requests for"), FromCache.ServiceNodes > 0);

	// Reproducible on any machine with this corpus, so it is the one asserted: whatever the cache
	// holds, a request must never come out with FEWER inputs than the documents alone can supply.
	TestTrue(TEXT("the result cache never costs a request that the documents alone could build"),
		FromCache.Built >= FromDocuments.Built);

	AddInfo(FString::Printf(
		TEXT("Corpus: %d/%d canvases read; %d service-backed node(s) (%d non-service nodes skipped)."),
		FromCache.CanvasesRead, Files.Num(), FromCache.ServiceNodes, FromCache.NotServiceBacked));
	AddInfo(FString::Printf(
		TEXT("Documents alone: built %d/%d request(s), %d carry inputs."),
		FromDocuments.Built, FromDocuments.ServiceNodes, FromDocuments.WithInputs));
	AddInfo(FString::Printf(
		TEXT("With the result cache at '%ls': built %d/%d across %d distinct schema(s); %d carry inputs, %d persist mapping entries."),
		*StorageRoot, FromCache.Built, FromCache.ServiceNodes, FromCache.SchemasExercised.Num(),
		FromCache.WithInputs, FromCache.OutputEntries));

	ReportTally(TEXT("Refused (with the cache)"), FromCache.RefusalReasons, 12);
	AddInfo(FString::Printf(TEXT("Nodes with a pin that could not be routed: %d."), FromCache.NodesWithUnmapped));
	ReportTally(TEXT("Unroutable pins"), FromCache.UnmappedByPin, 12);
	ReportTally(TEXT("Wire keys actually sent"), FromCache.WireKeysUsed, 20);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
