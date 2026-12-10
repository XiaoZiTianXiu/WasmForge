// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasLlmRequest.h"

#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasFileTypes.h"
#include "UnrealCanvasImageDecode.h"
#include "UnrealCanvasJsonRead.h"
#include "UnrealCanvasNodeRunState.h"
#include "UnrealCanvasResultCache.h"
#include "Misc/Guid.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasLlmRequest"

/**
 * Every name here carries an `Llm` prefix, which is not tidiness.
 *
 * `ModelKey`, `PromptKey`, `DefaultModel` are the obvious names for what they hold, so other files in
 * this module have them too -- UnrealCanvasPinControlSpec has a local `ModelKey`. Unity builds concatenate
 * translation units, and an unprefixed file-scope constant here becomes a global that shadows that
 * local: a build break whose cause is in neither file, appearing and disappearing as the blob's file
 * set changes. See the same note on UnrealCanvasServiceRoutes.h, reached from the other direction.
 */
namespace
{
	const TCHAR* const LlmKindName = TEXT("llm");

	const TCHAR* const LlmPromptKey = TEXT("prompt");
	const TCHAR* const LlmModelKey = TEXT("model");
	const TCHAR* const LlmSystemPromptKey = TEXT("systemPrompt");
	const TCHAR* const LlmMaxTokensKey = TEXT("maxTokens");
	const TCHAR* const LlmTemperatureKey = TEXT("temperature");
	const TCHAR* const LlmOutputDataTypeKey = TEXT("outputDataType");

	const TCHAR* const LlmTextOutputType = TEXT("text");
	const TCHAR* const LlmSceneJsonOutputType = TEXT("sceneJson");

	/** The web's own defaults (`LlmAdapter.ts`), restated here so a node with a param missing behaves
	 *  identically in both clients instead of "identically except for temperature". */
	const TCHAR* const LlmDefaultModel = TEXT("claude-sonnet-4-6");
	constexpr int32 LlmDefaultMaxTokens = 2048;
	constexpr double LlmDefaultTemperature = 1.0;

	/** `Image 1`, `Image 2`, ... The web's `positionalImageSlotName`, and the same string the node body
	 *  puts on its pins -- which is the point: the label the model is told is the label the user sees. */
	FString LlmPositionalImageLabel(int32 Index)
	{
		return FString::Printf(TEXT("Image %d"), Index + 1);
	}
}

FName FUnrealCanvasLlmRequest::KindName()
{
	return FName(LlmKindName);
}

bool FUnrealCanvasLlmRequest::Handles(FName Kind)
{
	return Kind == KindName();
}

bool FUnrealCanvasLlmRequest::ModelSupportsTemperature(const FString& Model)
{
	if (Model.StartsWith(TEXT("claude-fable")))
	{
		return false;
	}

	// `claude-opus-<major>[-<minor>][-<date>]`, anchored at the start as the web's regex is.
	const FString OpusPrefix = TEXT("claude-opus-");
	if (!Model.StartsWith(OpusPrefix))
	{
		return true;
	}

	// Split into dash-separated parts and read the leading numbers. A trailing date (`4-1-20250805`)
	// is simply a third part nobody looks at.
	TArray<FString> Parts;
	Model.RightChop(OpusPrefix.Len()).ParseIntoArray(Parts, TEXT("-"));

	if (Parts.Num() == 0 || !Parts[0].IsNumeric())
	{
		// Not a versioned opus id at all (`claude-opus-latest`). The web's regex would not match either,
		// and its answer for a non-match is yes.
		return true;
	}

	const int32 Major = FCString::Atoi(*Parts[0]);

	// No minor means the newest of its line, so it reads as infinity rather than as zero -- otherwise
	// a future `claude-opus-5` would be treated as 5.0 and therefore older than 4.7.
	const int32 Minor = (Parts.Num() > 1 && Parts[1].IsNumeric()) ? FCString::Atoi(*Parts[1]) : MAX_int32;

	return Major < 4 || (Major == 4 && Minor < 7);
}

bool FUnrealCanvasLlmRequest::Build(
	const FUnrealCanvasBoardDoc& Doc,
	const FString& CanvasId,
	const FString& NodeId,
	const FUnrealCanvasResultCache& Cache,
	const FUnrealCanvasExternalInputs& External,
	FUnrealCanvasLlmRequest& OutRequest,
	FText& OutError)
{
	OutRequest = FUnrealCanvasLlmRequest();
	OutError = FText::GetEmpty();

	const TSharedPtr<FJsonObject> NodeJson = Doc.FindNodeById(NodeId);
	if (!NodeJson.IsValid())
	{
		OutError = FText::Format(
			LOCTEXT("NoNodeFmt", "Node {0} is not on this canvas."), FText::FromString(NodeId));
		return false;
	}

	const FString Kind = UnrealCanvasJson::ReadString(NodeJson, TEXT("kind"));
	if (!Handles(FName(*Kind)))
	{
		// Not a defensive assert: the launcher picks a route per node, and a route that quietly accepted
		// a node it does not handle would send an imageGenerator's params to Claude and get prose back.
		OutError = FText::Format(
			LOCTEXT("WrongKindFmt", "'{0}' is not a node the LLM route runs."), FText::FromString(Kind));
		return false;
	}

	OutRequest.CanvasId = CanvasId;
	OutRequest.NodeId = NodeId;

	const TSharedPtr<FJsonObject>* Params = nullptr;
	if (NodeJson->TryGetObjectField(TEXT("params"), Params) && Params)
	{
		OutRequest.NodeParams = *Params;

		const FString Model = UnrealCanvasJson::ReadString(*Params, LlmModelKey);
		OutRequest.Model = Model.IsEmpty() ? LlmDefaultModel : Model;
		OutRequest.SystemPrompt = UnrealCanvasJson::ReadString(*Params, LlmSystemPromptKey);
		OutRequest.MaxTokens = UnrealCanvasJson::ReadInt(**Params, LlmMaxTokensKey).Get(LlmDefaultMaxTokens);
		OutRequest.Temperature = UnrealCanvasJson::ReadNumber(*Params, LlmTemperatureKey).Get(LlmDefaultTemperature);

		// The prompt from params is the FALLBACK. What the pin resolves to wins, which is the same
		// order the web reads them in (`inputs["prompt"] ?? node.params["prompt"]`) and the reason a
		// Prompt node wired into an LLM does anything at all.
		OutRequest.Prompt = UnrealCanvasJson::ReadString(*Params, LlmPromptKey);

		const FString OutputDataType = UnrealCanvasJson::ReadString(*Params, LlmOutputDataTypeKey);
		if (OutputDataType == LlmSceneJsonOutputType)
		{
			// Refused by name rather than run as plain text. `sceneJson` means the response is parsed and
			// required to carry `schema_version`, and a downstream node reading a scene document would be
			// handed prose instead -- silently, and one node further from where it went wrong. Zero of the
			// corpus's 34 llm nodes select it, so this is a stated gap rather than a guessed shape.
			OutError = LOCTEXT("SceneJsonUnsupported",
				"This node is set to produce scene JSON, which this build does not parse yet. Set its output "
				"to text to run it here.");
			return false;
		}
		if (!OutputDataType.IsEmpty() && OutputDataType != LlmTextOutputType)
		{
			OutError = FText::Format(
				LOCTEXT("UnknownOutputTypeFmt", "This node asks for '{0}' output, which this build does not produce."),
				FText::FromString(OutputDataType));
			return false;
		}
	}

	// One resolution pass, shared with every service run: edge -> pin value -> paste bake.
	for (const FUnrealCanvasResolvedInput& Input : FUnrealCanvasRunRequest::ResolveNodeInputs(Doc, CanvasId, NodeId, Cache, External))
	{
		const EUnrealCanvasMediaKind Family = UnrealCanvasFileTypes::KindFromDataType(Input.DataType);

		// Routing before resolution, as the service route does: whether a Claude call has anywhere to put
		// this pin is a fact about the call, and asking its upstream for a value first would turn "an LLM
		// takes no mesh" into "the mesh node has not run".
		const bool bIsPrompt = Family == EUnrealCanvasMediaKind::Text && Input.PinName == LlmPromptKey;
		// Every image-typed input pin, whatever it is called -- the bundle receptacle holding a set and
		// inline `Image 1`/`Image 2` pins alike, with no pin-name literal a rename could break.
		const bool bIsImage = Family == EUnrealCanvasMediaKind::Image;

		if (!bIsPrompt && !bIsImage)
		{
			if (Input.Values.Num() == 0)
			{
				// Silent: a node carries the pins its KIND declares, and an unwired one it cannot use is
				// not a fact about this run.
				continue;
			}

			const FString What = UnrealCanvasFileTypes::ToString(Family);
			OutRequest.UnmappedPins.Add(FUnrealCanvasRunUnmappedPin{
				Input.PinName, Input.DataType,
				Family != EUnrealCanvasMediaKind::Text
					? FString::Printf(TEXT("an LLM call takes a prompt and images, not %s"),
						What.IsEmpty() ? *Input.DataType.ToString() : *What)
					// A second text pin is the likelier mistake of the two, and the fix is different: the
					// value is usable, it is just arriving somewhere the call does not read.
					: FString::Printf(TEXT("an LLM reads its prompt from the 'prompt' input, not from '%s'"),
						*Input.PinName) });
			continue;
		}

		if (Input.Values.Num() == 0)
		{
			// Hard failure, not a fallback to `params.prompt`. A prompt pin that resolves to nothing means
			// the upstream has not run or its recorded value has moved, and answering the OLD prompt in
			// that case produces a plausible reply to a question nobody asked -- which reads as success.
			OutError = Input.bWired
				? FText::Format(
					LOCTEXT("UnresolvedInputFmt", "The node wired to '{0}' has no {1} result yet -- run it first."),
					FText::FromString(Input.PinName),
					FText::FromString(UnrealCanvasFileTypes::ToString(Family)))
				: FText::Format(
					LOCTEXT("UnresolvedPinValueFmt", "'{0}' holds a value that is not {1} this build can find: {2}"),
					FText::FromString(Input.PinName),
					FText::FromString(UnrealCanvasFileTypes::ToString(Family)),
					FText::FromString(FString::Join(Input.Literals, TEXT(", "))));
			return false;
		}

		if (bIsImage)
		{
			for (const FString& Path : Input.Values)
			{
				OutRequest.Images.Add(FUnrealCanvasLlmImage{ LlmPositionalImageLabel(OutRequest.Images.Num()), Path });
			}
		}
		else
		{
			// What the pin resolves to beats what params hold, which is the web's own order
			// (`inputs["prompt"] ?? node.params["prompt"]`) and the reason a Prompt node wired into an LLM
			// does anything at all.
			OutRequest.Prompt = Input.Values[0];
		}
	}

	if (OutRequest.Prompt.TrimStartAndEnd().IsEmpty() && OutRequest.Images.Num() == 0)
	{
		// The web's wording, verbatim. Refused here rather than sent, because the provider's own answer
		// to an empty request is a 400 that says less than this does.
		OutError = LOCTEXT("EmptyCall", "LLM: provide a prompt or connect at least one image");
		return false;
	}

	return true;
}

TSharedRef<FJsonObject> FUnrealCanvasLlmRequest::ToMessagesJson(const TArray<FUnrealCanvasVisionImage>& Encoded) const
{
	TArray<TSharedPtr<FJsonValue>> Content;

	for (int32 Index = 0; Index < Encoded.Num(); ++Index)
	{
		const FUnrealCanvasVisionImage& Image = Encoded[Index];
		if (!Image.IsValid())
		{
			continue;
		}

		// The label block first. Without it an image is only addressable by its position in the array,
		// which is not something a user can write a prompt against.
		if (Images.IsValidIndex(Index) && !Images[Index].Label.IsEmpty())
		{
			TSharedRef<FJsonObject> LabelBlock = MakeShared<FJsonObject>();
			LabelBlock->SetStringField(TEXT("type"), TEXT("text"));
			LabelBlock->SetStringField(TEXT("text"), Images[Index].Label);
			Content.Add(MakeShared<FJsonValueObject>(LabelBlock));
		}

		TSharedRef<FJsonObject> Source = MakeShared<FJsonObject>();
		Source->SetStringField(TEXT("type"), TEXT("base64"));
		Source->SetStringField(TEXT("media_type"), Image.MediaType);
		Source->SetStringField(TEXT("data"), Image.Base64);

		TSharedRef<FJsonObject> ImageBlock = MakeShared<FJsonObject>();
		ImageBlock->SetStringField(TEXT("type"), TEXT("image"));
		ImageBlock->SetObjectField(TEXT("source"), Source);
		Content.Add(MakeShared<FJsonValueObject>(ImageBlock));
	}

	TSharedRef<FJsonObject> Message = MakeShared<FJsonObject>();
	Message->SetStringField(TEXT("role"), TEXT("user"));

	if (Content.Num() == 0)
	{
		// A bare string, not a one-element array. Both are legal, and this is the shape the web sends for
		// a text-only call -- worth matching exactly on the one wire where the two clients' requests can
		// be compared against each other.
		Message->SetStringField(TEXT("content"), Prompt);
	}
	else
	{
		// The prompt LAST, after the images. "Look at Image 2" is only resolvable when the images have
		// already been named.
		if (!Prompt.IsEmpty())
		{
			TSharedRef<FJsonObject> TextBlock = MakeShared<FJsonObject>();
			TextBlock->SetStringField(TEXT("type"), TEXT("text"));
			TextBlock->SetStringField(TEXT("text"), Prompt);
			Content.Add(MakeShared<FJsonValueObject>(TextBlock));
		}
		Message->SetArrayField(TEXT("content"), Content);
	}

	TArray<TSharedPtr<FJsonValue>> Messages;
	Messages.Add(MakeShared<FJsonValueObject>(Message));

	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("model"), Model);
	Body->SetNumberField(TEXT("max_tokens"), MaxTokens);
	Body->SetArrayField(TEXT("messages"), Messages);

	if (!SystemPrompt.TrimStartAndEnd().IsEmpty())
	{
		Body->SetStringField(TEXT("system"), SystemPrompt);
	}
	if (ModelSupportsTemperature(Model))
	{
		Body->SetNumberField(TEXT("temperature"), Temperature);
	}

	return Body;
}

TSharedRef<FJsonObject> FUnrealCanvasLlmRequest::BuildResultVersion(const FString& Text) const
{
	TSharedRef<FJsonObject> OutputValues = MakeShared<FJsonObject>();
	OutputValues->SetStringField(TEXT("text"), Text);

	TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
	Metadata->SetStringField(TEXT("text"), Text);
	Metadata->SetStringField(TEXT("model"), Model);
	Metadata->SetStringField(TEXT("systemPrompt"), SystemPrompt);
	Metadata->SetNumberField(TEXT("temperature"), Temperature);
	Metadata->SetNumberField(TEXT("maxTokens"), MaxTokens);
	Metadata->SetNumberField(TEXT("imageCount"), Images.Num());

	// Keyed by pin NAME, which for this kind is `text` -- the node's one output pin. This is the field
	// FUnrealCanvasNodeResult reads first, so it is what makes the version render.
	Metadata->SetObjectField(TEXT("_outputValues"), OutputValues);

	// The node's whole param bag, as the web writes it. A clone, so a later edit to the node's params
	// cannot rewrite the record of what this run actually used.
	if (NodeParams.IsValid())
	{
		Metadata->SetObjectField(TEXT("_executionParams"), UnrealCanvasJson::CloneObject(NodeParams));
	}

	// No `cacheKey`. The web writes an 8-hex digest of its own cache identity here; nothing in this
	// port computes web cache keys, and a value that did not match the web's would be worse than its
	// absence -- the other client would treat this version as cached under a key it will never hash to.

	TSharedRef<FJsonObject> Version = MakeShared<FJsonObject>();
	Version->SetStringField(TEXT("id"), FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower));
	Version->SetNumberField(TEXT("timestamp"), FUnrealCanvasNodeRunState::NowMs());

	// Present and empty, not omitted. A text result has no file, and every reader that walks `files`
	// walks it unconditionally -- all 55 corpus versions carry the empty array.
	Version->SetArrayField(TEXT("files"), TArray<TSharedPtr<FJsonValue>>());
	Version->SetObjectField(TEXT("metadata"), Metadata);

	return Version;
}

#undef LOCTEXT_NAMESPACE
