// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasRunRequest.h"

class FJsonObject;
class FUnrealCanvasBoardDoc;
class FUnrealCanvasResultCache;
struct FUnrealCanvasVisionImage;

/**
 * Turning an `llm` node into one Claude Messages call.
 *
 * The `llm` kind is the one runnable thing in Unreal Canvas that is NOT dispatched through
 * `/api/services/execute`: the node kind manifest gives it no `serviceCategory` and no
 * `modelParamKey`, because there is no service schema behind it -- the web calls Claude straight
 * from the frontend (`src/lib/llm/claudeMessage.ts`, driven by `src/lib/engine/adapters/LlmAdapter.ts`).
 * This is the same call made from the editor, and the reason it is worth having at all is that an
 * LLM is how a graph reasons about its own content: reading a reference image, picking a label,
 * writing the spatial conditioning for the generator downstream.
 *
 * Split pure/impure like FUnrealCanvasRunRequest, for the same reason: `Build` is a function of
 * (document, result cache) with no network and no credentials, so what a node WOULD send is
 * checkable against the real corpus headless. FUnrealCanvasLlmRun owns the half that needs a key.
 *
 * What it deliberately does not do:
 *
 *  - **No `cacheKey`.** The web writes one into the result metadata; this port does not compute web
 *    cache keys anywhere, and a key that does not match the web's is worse than none -- it would
 *    claim a cache identity the other client would then miss on.
 *  - **No `sceneJson` output.** `params.outputDataType` can be `"sceneJson"` in the web, which
 *    parses the response and requires a `schema_version` field. Zero of the 34 `llm` nodes in the
 *    reference corpus use it, so rather than guess at a document shape nothing here can verify,
 *    `Build` refuses that setting by name and says so.
 */

/** One image going up with the prompt, and the name the prompt can refer to it by. */
struct FUnrealCanvasLlmImage
{
	/** `Image 1`, `Image 2`, ... Positional, and matching the pin labels on the node body, because
	 *  that is the string a user types against in the prompt. */
	FString Label;

	FString Path;
};

/**
 * Everything one `llm` node would send, resolved from its document.
 *
 * Field defaults are the web adapter's defaults, so a node whose params are missing a key behaves
 * the same in both clients rather than "the same except for temperature".
 */
struct UNREALCANVASCLIENT_API FUnrealCanvasLlmRequest
{
	FString CanvasId;
	FString NodeId;

	FString Model = TEXT("claude-sonnet-4-6");
	FString SystemPrompt;
	FString Prompt;
	int32 MaxTokens = 2048;
	double Temperature = 1.0;

	/** In pin order, then in value order within a bundle receptacle. */
	TArray<FUnrealCanvasLlmImage> Images;

	/** Input pins whose value has nowhere to go in a Claude call -- a mesh wired into an LLM. Reported
	 *  rather than dropped, exactly as a service run reports one, so "it ignored my input" is a
	 *  sentence the user reads instead of a conclusion they reach. */
	TArray<FUnrealCanvasRunUnmappedPin> UnmappedPins;

	/** The node's own `params`, verbatim, for `metadata._executionParams` on the result version -- the
	 *  web writes the whole bag there and all 55 corpus versions carry it. Kept as the source object
	 *  rather than a re-derived subset so a param this port has never heard of still round-trips. */
	TSharedPtr<FJsonObject> NodeParams;

	/**
	 * The one place the direct route's name is written down.
	 *
	 * It is the Unreal Canvas node `kind` in the Slate editor and the generator's `ServiceCategory` on
	 * Canvas, which is not a coincidence: migration maps the kind straight onto the category, so both
	 * hosts are naming the same thing and both should ask here rather than spell it.
	 *
	 * Prefer `Handles` -- a predicate cannot be misused as a label. This exists for the one caller
	 * that has to OFFER the name (the Canvas category picker) rather than test it.
	 */
	static FName KindName();

	/** Whether this kind is dispatched by the LLM direct route rather than through a service schema.
	 *
	 *  FUnrealCanvasRunLauncher and UUnrealCanvasBoardGenerator ask this instead of testing the id themselves, so
	 *  neither carries a per-kind conditional; if a second direct route ever appears, this is one of
	 *  two predicates to consult and THEN a registry earns its place. */
	static bool Handles(FName Kind);

	/**
	 * Build the call for one node, or fail with a reason fit to show a user.
	 *
	 * Input precedence is not this file's business: it asks FUnrealCanvasRunRequest::ResolveNodeInputs, so a
	 * prompt typed on the pin, one arriving down a wire, and one left behind by a paste all reach
	 * Claude for exactly the reason they reach a generator.
	 *
	 * Refuses an empty call -- no prompt and no images -- with the web's own wording, because a
	 * request with nothing in it costs a round trip to be told the same thing.
	 */
	static bool Build(
		const FUnrealCanvasBoardDoc& Doc,
		const FString& CanvasId,
		const FString& NodeId,
		const FUnrealCanvasResultCache& Cache,
		const FUnrealCanvasExternalInputs& External,
		FUnrealCanvasLlmRequest& OutRequest,
		FText& OutError);

	/**
	 * The `/v1/messages` body, given images already encoded.
	 *
	 * Encoding is the caller's step because it reads files; this stays pure so the body is testable.
	 *
	 * `Encoded` is positional against `Images`, and an invalid entry is SKIPPED rather than compacted
	 * out -- so a hole leaves `Image 1` and `Image 3`, never a renumbered `Image 2`. That is defence in
	 * depth and not the mechanism: FUnrealCanvasLlmRun refuses the whole run on the first image it cannot
	 * encode, because a model shown two of three images answers confidently about the two.
	 *
	 * Shape notes, all mirroring the web: a label text block precedes each image so the model has a
	 * stable name for it; the prompt text block comes LAST, after the images, which is what makes
	 * "look at Image 2" resolvable; and `content` is a bare string rather than a one-element array
	 * when there are no images at all.
	 */
	TSharedRef<FJsonObject> ToMessagesJson(const TArray<FUnrealCanvasVisionImage>& Encoded) const;

	/**
	 * Whether this model still accepts `temperature`.
	 *
	 * Sampling params were removed on Opus >= 4.7 and on Fable, and sending one to a model that
	 * dropped it 400s the whole call. Silently omitted rather than refused, matching
	 * `modelSupportsTemperature` in `src/lib/llm/claudeMessage.ts`: an `llm` node pointed at a newer
	 * model should get an answer, not a lecture about a param it never set.
	 */
	static bool ModelSupportsTemperature(const FString& Model);

	/**
	 * The result document to append as this node's newest version, given the model's reply.
	 *
	 * Shape verified against 55 real `llm` result versions in the reference corpus rather than
	 * invented: `files` is an empty array (a text result has no file), the text lands in BOTH
	 * `metadata.text` and `metadata._outputValues.text`, and `_executionParams` records what was
	 * sent. FUnrealCanvasNodeResult already reads `_outputValues` first and falls back to `metadata.text`,
	 * so a version in this shape renders in the node's text tile with no further wiring.
	 *
	 * `type` is absent because FUnrealCanvasRunCoordinator::AppendResultVersion stamps it -- one writer of
	 * that field, whichever route produced the result.
	 */
	TSharedRef<FJsonObject> BuildResultVersion(const FString& Text) const;
};
