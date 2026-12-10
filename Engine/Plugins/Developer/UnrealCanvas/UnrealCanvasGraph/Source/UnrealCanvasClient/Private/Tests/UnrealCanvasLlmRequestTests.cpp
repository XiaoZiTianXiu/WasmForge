// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasLlmRequest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasImageDecode.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/UnrealCanvasTestContainer.h"

/**
 * What an LLM call has to get right, checked with no key, no network and no editor.
 *
 * The failure this file exists for is not a crash and not a 400. It is a call that succeeds: Claude
 * is fluent about whatever it was given, so a prompt taken from the wrong place, an image dropped on
 * the way up, or a temperature sent to a model that removed it all produce an answer that reads
 * exactly like a correct one. Nothing downstream can tell the difference, and neither can the user.
 *
 * So every assertion below is about a request that would have been *plausible*: the old prompt
 * answered instead of the new one, `Image 2` referring to the third image, `params.prompt` winning
 * over the pin a user just wired.
 */
namespace UnrealCanvasLlmRequestTest
{
	using UnrealCanvasTest::FMemoryContainer;

	/**
	 * One canvas, one `llm` node per rule.
	 *
	 * Upstreams record their values in `_outputValues` rather than on disk, which is both what the web
	 * writes and what lets this run with an unconfigured cache -- a builder that needed the cache to
	 * route a wired prompt would fail every case here.
	 */
	const FString LlmFixtureCanvas = TEXT(R"JSON(
{
  "id": "cnv-llm",
  "name": "LLM Fixture",
  "nodes": [
    {
      "id": "txt-src", "kind": "textInput", "name": "Prompt", "x": 0, "y": 0,
      "params": { "text": "describe the two references" },
      "pins": [ { "id": "p-txt-out", "name": "text", "dataType": "text", "direction": "output" } ]
    },
    {
      "id": "img-a", "kind": "imageGenerator", "name": "Source A", "x": 0, "y": 200,
      "params": { "modelId": "fixture-image" },
      "pins": [ { "id": "p-a-out", "name": "image", "dataType": "image", "direction": "output" } ],
      "versions": [
        { "id": "v-a", "type": "result",
          "metadata": { "_outputValues": { "image": "C:/store/blobs/aa/source-a.png" } } }
      ],
      "activeVersionIndex": 0
    },
    {
      "id": "img-b", "kind": "imageGenerator", "name": "Source B", "x": 0, "y": 400,
      "params": { "modelId": "fixture-image" },
      "pins": [ { "id": "p-b-out", "name": "image", "dataType": "image", "direction": "output" } ],
      "versions": [
        { "id": "v-b", "type": "result",
          "metadata": { "_outputValues": { "image": "C:/store/blobs/bb/source-b.png" } } }
      ],
      "activeVersionIndex": 0
    },
    {
      "id": "mesh-src", "kind": "meshGenerator", "name": "Mesh", "x": 0, "y": 600,
      "params": { "modelId": "fixture-mesh" },
      "pins": [ { "id": "p-m-out", "name": "mesh", "dataType": "mesh", "direction": "output" } ],
      "versions": [
        { "id": "v-m", "type": "result",
          "metadata": { "_outputValues": { "mesh": "C:/store/blobs/cc/thing.glb" } } }
      ],
      "activeVersionIndex": 0
    },
    {
      "id": "not-run", "kind": "llm", "name": "Upstream Assistant", "x": 0, "y": 800,
      "params": { "model": "claude-sonnet-4-6" },
      "pins": [ { "id": "p-nr-out", "name": "text", "dataType": "text", "direction": "output" } ]
    },

    {
      "id": "llm-plain", "kind": "llm", "name": "Plain", "x": 400, "y": 0,
      "params": { "prompt": "hello" },
      "pins": [ { "id": "p-plain-out", "name": "text", "dataType": "text", "direction": "output" } ]
    },
    {
      "id": "llm-params", "kind": "llm", "name": "Configured", "x": 400, "y": 100,
      "params": {
        "prompt": "hello",
        "model": "claude-opus-4-1",
        "systemPrompt": "You are terse.",
        "maxTokens": 512,
        "temperature": 0.2,
        "outputDataType": "text"
      },
      "pins": [ { "id": "p-cfg-out", "name": "text", "dataType": "text", "direction": "output" } ]
    },
    {
      "id": "llm-wired", "kind": "llm", "name": "Wired", "x": 400, "y": 200,
      "params": { "prompt": "the params prompt, which must lose" },
      "pins": [
        { "id": "p-w-prompt", "name": "prompt",  "dataType": "text",  "direction": "input" },
        { "id": "p-w-img1",   "name": "Image 1", "dataType": "image", "direction": "input" },
        { "id": "p-w-img2",   "name": "Image 2", "dataType": "image", "direction": "input" },
        { "id": "p-w-out",    "name": "text",    "dataType": "text",  "direction": "output" }
      ]
    },
    {
      "id": "llm-mesh", "kind": "llm", "name": "Mesh Fed", "x": 400, "y": 400,
      "params": { "prompt": "what is this" },
      "pins": [
        { "id": "p-mesh-in",  "name": "Mesh Ref", "dataType": "mesh", "direction": "input" },
        { "id": "p-mesh-out", "name": "text",     "dataType": "text", "direction": "output" }
      ]
    },
    {
      "id": "llm-notes", "kind": "llm", "name": "Second Text", "x": 400, "y": 500,
      "params": { "prompt": "what is this" },
      "pins": [
        { "id": "p-notes-in",  "name": "notes", "dataType": "text", "direction": "input" },
        { "id": "p-notes-out", "name": "text",  "dataType": "text", "direction": "output" }
      ]
    },
    {
      "id": "llm-unwired-mesh", "kind": "llm", "name": "Unwired Mesh", "x": 400, "y": 550,
      "params": { "prompt": "what is this" },
      "pins": [
        { "id": "p-um-in",  "name": "Mesh Ref", "dataType": "mesh", "direction": "input" },
        { "id": "p-um-out", "name": "text",     "dataType": "text", "direction": "output" }
      ]
    },
    {
      "id": "llm-empty", "kind": "llm", "name": "Empty", "x": 400, "y": 600,
      "params": { "model": "claude-sonnet-4-6" },
      "pins": [ { "id": "p-empty-out", "name": "text", "dataType": "text", "direction": "output" } ]
    },
    {
      "id": "llm-scene", "kind": "llm", "name": "Scene JSON", "x": 400, "y": 700,
      "params": { "prompt": "lay out a room", "outputDataType": "sceneJson" },
      "pins": [ { "id": "p-scene-out", "name": "text", "dataType": "text", "direction": "output" } ]
    },
    {
      "id": "llm-audio-out", "kind": "llm", "name": "Unknown Output", "x": 400, "y": 750,
      "params": { "prompt": "say something", "outputDataType": "audio" },
      "pins": [ { "id": "p-ao-out", "name": "text", "dataType": "text", "direction": "output" } ]
    },
    {
      "id": "llm-unresolved", "kind": "llm", "name": "Unresolved", "x": 400, "y": 800,
      "params": { "prompt": "the stale prompt" },
      "pins": [
        { "id": "p-unres-in",  "name": "prompt", "dataType": "text", "direction": "input" },
        { "id": "p-unres-out", "name": "text",   "dataType": "text", "direction": "output" }
      ]
    },
    {
      "id": "llm-pinvalue", "kind": "llm", "name": "Pin Value", "x": 400, "y": 900,
      "params": { "prompt": "from params" },
      "pins": [
        { "id": "p-pv-in",  "name": "prompt", "dataType": "text", "direction": "input", "value": "from the pin" },
        { "id": "p-pv-out", "name": "text",   "dataType": "text", "direction": "output" }
      ]
    },
    {
      "id": "not-an-llm", "kind": "imageGenerator", "name": "Not An LLM", "x": 800, "y": 0,
      "params": { "modelId": "fixture-image" },
      "pins": [ { "id": "p-nal-out", "name": "image", "dataType": "image", "direction": "output" } ]
    }
  ],
  "edges": [
    { "id": "e1", "sourceNodeId": "txt-src",  "sourcePinId": "p-txt-out", "targetNodeId": "llm-wired", "targetPinId": "p-w-prompt" },
    { "id": "e2", "sourceNodeId": "img-a",    "sourcePinId": "p-a-out",   "targetNodeId": "llm-wired", "targetPinId": "p-w-img1" },
    { "id": "e3", "sourceNodeId": "img-b",    "sourcePinId": "p-b-out",   "targetNodeId": "llm-wired", "targetPinId": "p-w-img2" },
    { "id": "e4", "sourceNodeId": "mesh-src", "sourcePinId": "p-m-out",   "targetNodeId": "llm-mesh",  "targetPinId": "p-mesh-in" },
    { "id": "e5", "sourceNodeId": "txt-src",  "sourcePinId": "p-txt-out", "targetNodeId": "llm-notes", "targetPinId": "p-notes-in" },
    { "id": "e6", "sourceNodeId": "not-run",  "sourcePinId": "p-nr-out",  "targetNodeId": "llm-unresolved", "targetPinId": "p-unres-in" }
  ]
}
)JSON");

	/** A vision image with no file behind it -- the encoder is tested in its own suite, and what
	 *  ToMessagesJson needs is only the two fields it writes onto the wire. */
	FUnrealCanvasVisionImage FakeEncoded(const TCHAR* MediaType, const TCHAR* Base64)
	{
		FUnrealCanvasVisionImage Image;
		Image.MediaType = MediaType;
		Image.Base64 = Base64;
		Image.EncodedBytes = FCString::Strlen(Base64);
		return Image;
	}

	/**
	 * The content blocks of a body, as `type:value` strings -- so an assertion can state the whole
	 * shape on one line instead of walking a JSON array by hand.
	 *
	 * A `content` that is a bare string reports as `string:<text>`, which is the distinction worth
	 * being able to see: a one-element array and a bare string are both legal and only one is what the
	 * web sends.
	 */
	FString DescribeContent(const TSharedRef<FJsonObject>& Body)
	{
		const TArray<TSharedPtr<FJsonValue>>* Messages = nullptr;
		if (!Body->TryGetArrayField(TEXT("messages"), Messages) || !Messages || Messages->Num() != 1)
		{
			return TEXT("<no single message>");
		}

		const TSharedPtr<FJsonObject>* Message = nullptr;
		if (!(*Messages)[0]->TryGetObject(Message) || !Message)
		{
			return TEXT("<message is not an object>");
		}

		const TSharedPtr<FJsonValue> Content = (*Message)->TryGetField(TEXT("content"));
		if (!Content.IsValid())
		{
			return TEXT("<absent>");
		}
		if (Content->Type == EJson::String)
		{
			return FString::Printf(TEXT("string:%s"), *Content->AsString());
		}

		TArray<FString> Parts;
		for (const TSharedPtr<FJsonValue>& Value : Content->AsArray())
		{
			const TSharedPtr<FJsonObject>* Block = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Block) || !Block)
			{
				Parts.Add(TEXT("<not an object>"));
				continue;
			}

			FString Type;
			(*Block)->TryGetStringField(TEXT("type"), Type);

			if (Type == TEXT("text"))
			{
				FString Text;
				(*Block)->TryGetStringField(TEXT("text"), Text);
				Parts.Add(FString::Printf(TEXT("text:%s"), *Text));
			}
			else if (Type == TEXT("image"))
			{
				const TSharedPtr<FJsonObject>* Source = nullptr;
				FString MediaType;
				FString Data;
				if ((*Block)->TryGetObjectField(TEXT("source"), Source) && Source)
				{
					(*Source)->TryGetStringField(TEXT("media_type"), MediaType);
					(*Source)->TryGetStringField(TEXT("data"), Data);
				}
				Parts.Add(FString::Printf(TEXT("image:%s/%s"), *MediaType, *Data));
			}
			else
			{
				Parts.Add(FString::Printf(TEXT("%s:?"), *Type));
			}
		}
		return FString::Join(Parts, TEXT(" | "));
	}

	/** The unmapped pins as `name(reason)` strings, joined -- one assertion instead of a loop. */
	FString DescribeUnmapped(const FUnrealCanvasLlmRequest& Request)
	{
		TArray<FString> Parts;
		for (const FUnrealCanvasRunUnmappedPin& Pin : Request.UnmappedPins)
		{
			Parts.Add(FString::Printf(TEXT("%s(%s)"), *Pin.PinName, *Pin.Reason));
		}
		return FString::Join(Parts, TEXT(", "));
	}

	/** The images as `label=path` strings, joined. Labels are the whole point of the array's order. */
	FString DescribeImages(const FUnrealCanvasLlmRequest& Request)
	{
		TArray<FString> Parts;
		for (const FUnrealCanvasLlmImage& Image : Request.Images)
		{
			Parts.Add(FString::Printf(TEXT("%s=%s"), *Image.Label, *Image.Path));
		}
		return FString::Join(Parts, TEXT(", "));
	}
}

// ── Routing ──────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasLlmRequestBuildTest, "UnrealCanvas.LlmRequest.Build", UnrealCanvasTest::Flags)

bool FUnrealCanvasLlmRequestBuildTest::RunTest(const FString&)
{
	using namespace UnrealCanvasLlmRequestTest;

	FUnrealCanvasBoardDoc Doc(MakeShared<FMemoryContainer>(FString(LlmFixtureCanvas), TEXT("cnv-llm")));
	FText Error;

	if (!TestTrue(TEXT("fixture canvas parses"), Doc.Load(Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	// Unconfigured, deliberately: everything here resolves out of the document.
	const FUnrealCanvasResultCache Cache{};

	auto Build = [&](const TCHAR* NodeId, FUnrealCanvasLlmRequest& OutRequest, FText& OutError)
	{
		return FUnrealCanvasLlmRequest::Build(
			Doc, TEXT("cnv-llm"), NodeId, Cache, FUnrealCanvasExternalInputs::None(), OutRequest, OutError);
	};

	TestTrue(TEXT("the llm kind is the one this route handles"), FUnrealCanvasLlmRequest::Handles(FName(TEXT("llm"))));
	TestFalse(TEXT("a generator is not"), FUnrealCanvasLlmRequest::Handles(FName(TEXT("imageGenerator"))));

	// ── Defaults ──
	{
		FUnrealCanvasLlmRequest Request;
		if (TestTrue(TEXT("a params-only node builds"), Build(TEXT("llm-plain"), Request, Error)))
		{
			TestEqual(TEXT("prompt from params"), Request.Prompt, FString(TEXT("hello")));

			// The web's defaults, not this port's opinion. A node whose params omit these must behave
			// identically in both clients rather than identically-except-for-temperature.
			TestEqual(TEXT("default model"), Request.Model, FString(TEXT("claude-sonnet-4-6")));
			TestEqual(TEXT("default max tokens"), Request.MaxTokens, 2048);
			TestEqual(TEXT("default temperature"), Request.Temperature, 1.0);
			TestEqual(TEXT("no images"), Request.Images.Num(), 0);
			TestEqual(TEXT("nothing unmapped"), Request.UnmappedPins.Num(), 0);
		}
		else
		{
			AddError(Error.ToString());
		}
	}

	// ── Params are read, and kept for the result record ──
	{
		FUnrealCanvasLlmRequest Request;
		if (TestTrue(TEXT("a configured node builds"), Build(TEXT("llm-params"), Request, Error)))
		{
			TestEqual(TEXT("model"), Request.Model, FString(TEXT("claude-opus-4-1")));
			TestEqual(TEXT("system prompt"), Request.SystemPrompt, FString(TEXT("You are terse.")));
			TestEqual(TEXT("max tokens"), Request.MaxTokens, 512);
			TestEqual(TEXT("temperature"), Request.Temperature, 0.2);

			// The whole bag, not a re-derived subset: a param this build has never heard of still has to
			// round-trip into `_executionParams`.
			if (TestTrue(TEXT("node params kept"), Request.NodeParams.IsValid()))
			{
				TestEqual(TEXT("kept verbatim"),
					Request.NodeParams->GetStringField(TEXT("systemPrompt")), FString(TEXT("You are terse.")));
			}
		}
		else
		{
			AddError(Error.ToString());
		}
	}

	// ── A wired prompt beats params, and images are labelled by position ──
	{
		FUnrealCanvasLlmRequest Request;
		if (TestTrue(TEXT("a wired node builds"), Build(TEXT("llm-wired"), Request, Error)))
		{
			// The one that matters most on this path. `params.prompt` is a stale copy of whatever was
			// typed before the wire went in, and answering it produces a fluent reply to a question
			// nobody asked -- indistinguishable from success.
			TestEqual(TEXT("the pin wins over params"),
				Request.Prompt, FString(TEXT("describe the two references")));

			// Positional, in document pin order. If these ever renumber, "look at Image 2" silently
			// starts meaning a different picture.
			TestEqual(TEXT("images labelled in pin order"),
				DescribeImages(Request),
				FString(TEXT("Image 1=C:/store/blobs/aa/source-a.png, Image 2=C:/store/blobs/bb/source-b.png")));
			TestEqual(TEXT("nothing unmapped"), Request.UnmappedPins.Num(), 0);
		}
		else
		{
			AddError(Error.ToString());
		}
	}

	// ── A pin value beats params too, with no wire in sight ──
	{
		FUnrealCanvasLlmRequest Request;
		if (TestTrue(TEXT("a pin-value node builds"), Build(TEXT("llm-pinvalue"), Request, Error)))
		{
			TestEqual(TEXT("pins[].value beats params.prompt"), Request.Prompt, FString(TEXT("from the pin")));
		}
		else
		{
			AddError(Error.ToString());
		}
	}

	// ── Routing before resolution: a pin the call cannot use is reported, not failed ──
	{
		FUnrealCanvasLlmRequest Request;
		if (TestTrue(TEXT("a mesh-fed node still builds"), Build(TEXT("llm-mesh"), Request, Error)))
		{
			// Reported rather than refused *here* -- the caller decides -- and reported as a fact about
			// the CALL. "The mesh node has not run" would be a diagnosis of the wrong node.
			TestEqual(TEXT("the mesh pin is reported, naming the call's limit"),
				DescribeUnmapped(Request),
				FString(TEXT("Mesh Ref(an LLM call takes a prompt and images, not mesh)")));
			TestEqual(TEXT("the prompt still routed"), Request.Prompt, FString(TEXT("what is this")));
		}
		else
		{
			AddError(Error.ToString());
		}
	}

	// ── A second text pin is a different mistake, and gets a different sentence ──
	{
		FUnrealCanvasLlmRequest Request;
		if (TestTrue(TEXT("a second-text node builds"), Build(TEXT("llm-notes"), Request, Error)))
		{
			// The value is usable; it is just arriving somewhere the call does not read. Telling the user
			// an LLM "takes no text" would be false and would not name the fix.
			TestEqual(TEXT("a second text pin names where the prompt is read from"),
				DescribeUnmapped(Request),
				FString(TEXT("notes(an LLM reads its prompt from the 'prompt' input, not from 'notes')")));
		}
		else
		{
			AddError(Error.ToString());
		}
	}

	// ── An unusable pin with nothing on it is silent ──
	{
		FUnrealCanvasLlmRequest Request;
		if (TestTrue(TEXT("an unwired-mesh node builds"), Build(TEXT("llm-unwired-mesh"), Request, Error)))
		{
			// A node carries the pins its KIND declares. An unwired one the call cannot use is not a fact
			// about this run, and reporting it would put a warning on every node of the kind.
			TestEqual(TEXT("an empty unusable pin says nothing"), Request.UnmappedPins.Num(), 0);
		}
		else
		{
			AddError(Error.ToString());
		}
	}

	// ── Refusals ──
	{
		FUnrealCanvasLlmRequest Request;

		TestFalse(TEXT("an empty call is refused"), Build(TEXT("llm-empty"), Request, Error));
		TestEqual(TEXT("with the web's own wording"),
			Error.ToString(), FString(TEXT("LLM: provide a prompt or connect at least one image")));

		// Refused BEFORE the paid call, and by name. Running it as plain text would hand a downstream
		// scene reader prose, silently, one node further from where it went wrong.
		TestFalse(TEXT("sceneJson output is refused"), Build(TEXT("llm-scene"), Request, Error));
		TestTrue(TEXT("and says what to change"), Error.ToString().Contains(TEXT("scene JSON")));

		TestFalse(TEXT("an unknown output type is refused"), Build(TEXT("llm-audio-out"), Request, Error));
		TestTrue(TEXT("naming the type asked for"), Error.ToString().Contains(TEXT("audio")));

		// The one that must NOT fall back. `params.prompt` still holds "the stale prompt", and answering
		// it would look exactly like a successful run of the graph the user actually drew.
		TestFalse(TEXT("a wired prompt that resolves to nothing is a hard failure"),
			Build(TEXT("llm-unresolved"), Request, Error));
		TestTrue(TEXT("and blames the upstream, not the node"),
			Error.ToString().Contains(TEXT("run it first")));

		TestFalse(TEXT("a node this route does not handle is refused"),
			Build(TEXT("not-an-llm"), Request, Error));
		TestFalse(TEXT("a node that is not here at all is refused"),
			Build(TEXT("no-such-node"), Request, Error));
	}

	return true;
}

// ── The wire body ────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasLlmRequestMessagesTest, "UnrealCanvas.LlmRequest.Messages", UnrealCanvasTest::Flags)

bool FUnrealCanvasLlmRequestMessagesTest::RunTest(const FString&)
{
	using namespace UnrealCanvasLlmRequestTest;

	// ── Text only: a bare string, not a one-element array ──
	{
		FUnrealCanvasLlmRequest Request;
		Request.Prompt = TEXT("hello");
		Request.Model = TEXT("claude-sonnet-4-6");
		Request.MaxTokens = 2048;
		Request.Temperature = 1.0;

		const TSharedRef<FJsonObject> Body = Request.ToMessagesJson({});

		// Both shapes are legal to the provider. This is the one the web sends, and this is the one wire
		// where the two clients' requests can be compared against each other.
		TestEqual(TEXT("content is a bare string"), DescribeContent(Body), FString(TEXT("string:hello")));
		TestEqual(TEXT("model"), Body->GetStringField(TEXT("model")), FString(TEXT("claude-sonnet-4-6")));
		TestEqual(TEXT("max_tokens"), (int32)Body->GetNumberField(TEXT("max_tokens")), 2048);
		TestFalse(TEXT("no system field when there is no system prompt"), Body->HasField(TEXT("system")));
		TestTrue(TEXT("temperature sent for a model that takes it"), Body->HasField(TEXT("temperature")));
	}

	// ── Images: a label before each, the prompt LAST ──
	{
		FUnrealCanvasLlmRequest Request;
		Request.Prompt = TEXT("compare them");
		Request.SystemPrompt = TEXT("  ");
		Request.Images.Add(FUnrealCanvasLlmImage{ TEXT("Image 1"), TEXT("a.png") });
		Request.Images.Add(FUnrealCanvasLlmImage{ TEXT("Image 2"), TEXT("b.jpg") });

		const TSharedRef<FJsonObject> Body = Request.ToMessagesJson({
			FakeEncoded(TEXT("image/png"), TEXT("AAA")),
			FakeEncoded(TEXT("image/jpeg"), TEXT("BBB")) });

		// The prompt last is not cosmetic: "look at Image 2" is only resolvable once the images have
		// been named, and a prompt sent first is read against nothing.
		TestEqual(TEXT("label, image, label, image, then the prompt"),
			DescribeContent(Body),
			FString(TEXT("text:Image 1 | image:image/png/AAA | text:Image 2 | image:image/jpeg/BBB | text:compare them")));

		// Whitespace is not a system prompt.
		TestFalse(TEXT("a blank system prompt is omitted"), Body->HasField(TEXT("system")));
	}

	// ── An image that failed to encode keeps its neighbours' numbers ──
	{
		FUnrealCanvasLlmRequest Request;
		Request.Prompt = TEXT("what is in Image 3");
		Request.Images.Add(FUnrealCanvasLlmImage{ TEXT("Image 1"), TEXT("a.png") });
		Request.Images.Add(FUnrealCanvasLlmImage{ TEXT("Image 2"), TEXT("b.png") });
		Request.Images.Add(FUnrealCanvasLlmImage{ TEXT("Image 3"), TEXT("c.png") });

		// The runner refuses before it gets here, so this is the defence in depth rather than the
		// mechanism -- but if a hole ever does reach the wire it must be a HOLE and not a renumbering.
		// "Image 3" pointing at the second picture is a wrong answer that reads as a right one.
		const TSharedRef<FJsonObject> Body = Request.ToMessagesJson({
			FakeEncoded(TEXT("image/png"), TEXT("AAA")),
			FUnrealCanvasVisionImage(),
			FakeEncoded(TEXT("image/png"), TEXT("CCC")) });

		TestEqual(TEXT("a skipped image leaves a gap, it does not renumber the rest"),
			DescribeContent(Body),
			FString(TEXT("text:Image 1 | image:image/png/AAA | text:Image 3 | image:image/png/CCC | text:what is in Image 3")));
	}

	// ── System prompt ──
	{
		FUnrealCanvasLlmRequest Request;
		Request.Prompt = TEXT("hi");
		Request.SystemPrompt = TEXT("You are terse.");

		const TSharedRef<FJsonObject> Body = Request.ToMessagesJson({});
		TestEqual(TEXT("system prompt sent"),
			Body->GetStringField(TEXT("system")), FString(TEXT("You are terse.")));
	}

	// ── Temperature, per model ──
	{
		// Sending a sampling param to a model that removed it 400s the whole call, so this table is the
		// difference between an answer and an error for anyone who points an existing node at a newer
		// model.
		TestTrue(TEXT("sonnet takes temperature"), FUnrealCanvasLlmRequest::ModelSupportsTemperature(TEXT("claude-sonnet-4-6")));
		TestTrue(TEXT("haiku takes temperature"), FUnrealCanvasLlmRequest::ModelSupportsTemperature(TEXT("claude-haiku-4-5-20251001")));
		TestTrue(TEXT("opus 4.1 takes temperature"), FUnrealCanvasLlmRequest::ModelSupportsTemperature(TEXT("claude-opus-4-1")));
		TestTrue(TEXT("opus 4.1 with a date takes temperature"), FUnrealCanvasLlmRequest::ModelSupportsTemperature(TEXT("claude-opus-4-1-20250805")));
		TestTrue(TEXT("opus 3 takes temperature"), FUnrealCanvasLlmRequest::ModelSupportsTemperature(TEXT("claude-opus-3")));

		TestFalse(TEXT("opus 4.7 does not"), FUnrealCanvasLlmRequest::ModelSupportsTemperature(TEXT("claude-opus-4-7")));
		TestFalse(TEXT("fable does not"), FUnrealCanvasLlmRequest::ModelSupportsTemperature(TEXT("claude-fable-5")));

		// A bare major with no minor reads as the NEWEST of its line, not as x.0. Read the other way, a
		// future `claude-opus-5` would be treated as 5.0, judged older than 4.7, and sent a param it
		// removed -- a 400 on every call, arriving the day the model ships.
		TestFalse(TEXT("a bare newer major reads as the newest of its line"),
			FUnrealCanvasLlmRequest::ModelSupportsTemperature(TEXT("claude-opus-5")));

		// Not a versioned opus id at all. The web's regex would not match either, and its answer for a
		// non-match is yes.
		TestTrue(TEXT("an unversioned opus id falls through to yes"),
			FUnrealCanvasLlmRequest::ModelSupportsTemperature(TEXT("claude-opus-latest")));

		// Substring, not prefix: `x-claude-opus-3` is somebody else's id and must not be parsed as ours.
		TestTrue(TEXT("the opus test is anchored at the start"),
			FUnrealCanvasLlmRequest::ModelSupportsTemperature(TEXT("vendor-claude-opus-4-7")));

		FUnrealCanvasLlmRequest Request;
		Request.Prompt = TEXT("hi");
		Request.Model = TEXT("claude-opus-4-7");
		TestFalse(TEXT("and the body omits it rather than refusing the run"),
			Request.ToMessagesJson({})->HasField(TEXT("temperature")));
	}

	return true;
}

// ── The result version ───────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasLlmRequestResultTest, "UnrealCanvas.LlmRequest.Result", UnrealCanvasTest::Flags)

bool FUnrealCanvasLlmRequestResultTest::RunTest(const FString&)
{
	using namespace UnrealCanvasLlmRequestTest;

	FUnrealCanvasLlmRequest Request;
	Request.Model = TEXT("claude-sonnet-4-6");
	Request.SystemPrompt = TEXT("");
	Request.Prompt = TEXT("hello");
	Request.MaxTokens = 2048;
	Request.Temperature = 1.0;
	Request.Images.Add(FUnrealCanvasLlmImage{ TEXT("Image 1"), TEXT("a.png") });

	Request.NodeParams = MakeShared<FJsonObject>();
	Request.NodeParams->SetStringField(TEXT("prompt"), TEXT("hello"));
	Request.NodeParams->SetStringField(TEXT("aParamThisBuildHasNeverHeardOf"), TEXT("keep me"));

	const TSharedRef<FJsonObject> Version = Request.BuildResultVersion(TEXT("the answer"));

	TestTrue(TEXT("has an id"), !Version->GetStringField(TEXT("id")).IsEmpty());
	TestTrue(TEXT("has a numeric timestamp"), Version->GetNumberField(TEXT("timestamp")) > 0.0);

	// One writer of `type`, and it is FUnrealCanvasRunCoordinator::AppendResultVersion -- whichever route
	// produced the result.
	TestFalse(TEXT("does not stamp type itself"), Version->HasField(TEXT("type")));

	// Present and empty, not omitted. A text result has no file, and every reader that walks `files`
	// walks it unconditionally -- as all 55 corpus versions do.
	const TArray<TSharedPtr<FJsonValue>>* Files = nullptr;
	if (TestTrue(TEXT("files is present"), Version->TryGetArrayField(TEXT("files"), Files)) && Files != nullptr)
	{
		TestEqual(TEXT("and empty"), Files->Num(), 0);
	}

	const TSharedPtr<FJsonObject>* Metadata = nullptr;
	if (!TestTrue(TEXT("metadata is present"), Version->TryGetObjectField(TEXT("metadata"), Metadata)) || Metadata == nullptr)
	{
		return false;
	}

	TestEqual(TEXT("text"), (*Metadata)->GetStringField(TEXT("text")), FString(TEXT("the answer")));
	TestEqual(TEXT("model"), (*Metadata)->GetStringField(TEXT("model")), FString(TEXT("claude-sonnet-4-6")));
	TestEqual(TEXT("image count"), (int32)(*Metadata)->GetNumberField(TEXT("imageCount")), 1);

	// Present even when empty, which is what the corpus records.
	TestTrue(TEXT("systemPrompt is present even when empty"), (*Metadata)->HasField(TEXT("systemPrompt")));

	// The field FUnrealCanvasNodeResult reads FIRST, keyed by pin NAME -- `text` is this kind's one output
	// pin. Without it the version lands and the node still looks empty.
	const TSharedPtr<FJsonObject>* OutputValues = nullptr;
	if (TestTrue(TEXT("_outputValues is present"), (*Metadata)->TryGetObjectField(TEXT("_outputValues"), OutputValues))
		&& OutputValues != nullptr)
	{
		TestEqual(TEXT("keyed by the output pin's name"),
			(*OutputValues)->GetStringField(TEXT("text")), FString(TEXT("the answer")));
	}

	const TSharedPtr<FJsonObject>* ExecutionParams = nullptr;
	if (TestTrue(TEXT("_executionParams is present"), (*Metadata)->TryGetObjectField(TEXT("_executionParams"), ExecutionParams))
		&& ExecutionParams != nullptr)
	{
		TestEqual(TEXT("an unknown param round-trips"),
			(*ExecutionParams)->GetStringField(TEXT("aParamThisBuildHasNeverHeardOf")), FString(TEXT("keep me")));

		// A CLONE. Sharing the object would let a later edit to the node's params rewrite the record of
		// what this run actually used -- a version that lies about its own settings.
		Request.NodeParams->SetStringField(TEXT("prompt"), TEXT("edited after the run"));
		TestEqual(TEXT("and is a clone, not the live params"),
			(*ExecutionParams)->GetStringField(TEXT("prompt")), FString(TEXT("hello")));
	}

	// Deliberately absent. The web writes an 8-hex digest of its own cache identity here; nothing in
	// this port computes web cache keys, and a value that did not match would be worse than none --
	// the other client would treat this version as cached under a key it will never hash to.
	TestFalse(TEXT("no cacheKey is invented"), (*Metadata)->HasField(TEXT("cacheKey")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
