// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

class FUnrealCanvasBoardDoc;
class FUnrealCanvasNodeKindManifest;
class FUnrealCanvasResultCache;
class FUnrealCanvasServiceRegistry;
struct FUnrealCanvasServiceSchema;

/**
 * Turning one node into one `/api/services/execute` body -- and the persist mapping that goes with it.
 *
 * This is deliberately the WHOLE decision-making half of running a node, split out from
 * FUnrealCanvasRunCoordinator so it can be checked against the real canvas corpus with no server, no
 * editor, and no generation. Everything here is a pure function of (document, manifest, registry,
 * result cache); nothing here talks to the network.
 *
 * The three things it has to get right, none of which the server can infer:
 *
 *  1. **Which schema.** The node's model id lives under a param key that is NOT uniform across kinds
 *     (`modelId` for image/mesh/splat, `model` for video/audio), so the manifest carries the key and
 *     this reads it -- never a guess, never a per-kind switch.
 *  2. **Where each connected pin's value goes.** A service schema names its inputs; a node names its
 *     pins. They agree by construction for declared ports ("a service schema's pin id becomes the
 *     NODE pin's name"), and they deliberately do NOT agree for a bundle port, whose members are
 *     `Image 1`/`Image 2`/... on the node and collect into ONE array under the schema's own key. So
 *     the match is name-first, then by data type, and anything that matches neither is REPORTED
 *     rather than dropped -- a silently missing reference image is a generation that succeeds and
 *     ignores half its inputs.
 *  3. **Which output key belongs on which pin.** The server cannot infer this and nothing on the wire
 *     carries it: an execution's `outputs` is keyed by the SCHEMA's vocabulary, and only the node
 *     knows what it calls the pin `image` belongs on. The join happens client-side, in
 *     FUnrealCanvasExecutionOutcome::BuildFromOutputs, from `OutputPins` below. In the document it lands in,
 *     `_outputValues` is keyed by pin NAME and `_contentHashes` by pin ID, and getting either wrong
 *     lands a version whose node renders blank. See `docs/arch/ue-contracts.md`.
 */

/** An execution output key, and the node pin it belongs on. Both id and name, because the result
 *  document is keyed by both -- values by name, hashes by id. */
struct FUnrealCanvasRunOutputPin
{
	/** The key in the execution's `outputs` map -- `image`, `mesh`, `splat`, `video`, `audio`. */
	FString Key;

	FString PinId;
	FString PinName;
};

/** A node pin whose value could not be routed anywhere, and why. Carried rather than logged so the
 *  caller can refuse the run and say what would have been ignored. */
struct FUnrealCanvasRunUnmappedPin
{
	FString PinName;
	FName DataType;
	FString Reason;
};

namespace UnrealCanvasRunRequestText
{
	/**
	 * The refusal to show for pins the call has nowhere to put. Empty FText when `Pins` is empty, which
	 * is the caller's cue that there is nothing to refuse.
	 *
	 * Shared because both dispatch routes reach this conclusion and it is the same conclusion: a
	 * connected input the request cannot carry means dispatching would silently ignore something the
	 * user deliberately wired. Two copies of the sentence would be two wordings for the same fault --
	 * and the wording is the entire value of the report.
	 */
	UNREALCANVASCLIENT_API FText DescribeUnmappedPins(const TArray<FUnrealCanvasRunUnmappedPin>& Pins);
}

/**
 * Values a canvas is being run WITH that its own document cannot supply.
 *
 * A subgraph's `canvasInput` node is a hole: the child document records that a value arrives there
 * and nothing about what it is, because what it is belongs to whatever parent is running it. So a
 * container run resolves its own input wires on the parent canvas and hands the answers down.
 *
 * Keyed by the id of the pin an edge LEAVES BY inside the child -- a `canvasInput` node's output
 * pin -- which by Unreal Canvas's own convention is the same id as the container's input pin on the
 * parent, and which the web relies on too (`buildSubgraphExternalInputs` keys by the parent pin id
 * and `executor.ts` looks it up by the child pin id). Measured over the reference corpus: both
 * container input pins that exist match their child's `canvasInput` output pin by id, none by name
 * alone.
 *
 * Passed rather than stashed on the document deliberately. FUnrealCanvasRunRequest::Build claims to be a
 * pure function of (document, manifest, registry, cache) and that claim is what makes it testable
 * against the corpus with no server; a value smuggled onto the shared cached child document would
 * be hidden global state that two concurrent runs of the same subgraph would fight over.
 */
struct UNREALCANVASCLIENT_API FUnrealCanvasExternalInputs
{
	/** Source pin id -> a file path or a literal text value. Which one it is, is decided by the
	 *  extension, exactly as it is for a value read out of `_outputValues`. */
	TMap<FString, FString> ByPinId;

	bool IsEmpty() const { return ByPinId.Num() == 0; }

	/** The ordinary case: a canvas run on its own, with no parent above it. */
	static const FUnrealCanvasExternalInputs& None();
};

/**
 * One input pin of one node, with what the document says arrives there already resolved.
 *
 * The node's input surface WITHOUT a schema in the picture, which is the half of a run that is
 * common to every route. A service run then routes these into schema slots; a direct route -- the
 * `llm` node, which has no service schema at all -- reads them itself. Both get the same four-step
 * precedence, so a prompt typed on a pin reaches Claude for the same reason it reaches fal.
 */
struct FUnrealCanvasResolvedInput
{
	FString PinId;
	FString PinName;

	/** The pin's declared type, which is what selects the family its value was resolved AS. */
	FName DataType;

	/** What arrives: the text, for a text pin; an on-disk path, for a media one. More than one entry
	 *  only for a bundle receptacle holding an array -- the reference set is the pin's value. Empty
	 *  means nothing of the pin's own family could be resolved, which is a report for one caller and
	 *  a refusal for another; see FUnrealCanvasRunRequest::Build. */
	TArray<FString> Values;

	/** Fed by an edge rather than by its own value. Decides which of two error messages fits: an
	 *  upstream that has not run yet, or a recorded value that no longer resolves. */
	bool bWired = false;

	/** What the pin held before resolution, when it holds its own value. Kept so a refusal can name
	 *  the path it could not find rather than saying only that something was missing. */
	TArray<FString> Literals;
};

/**
 * One place a value can go in the execute body's `inputs`, derived from the schema alone.
 *
 * Public because it is the answer to "what inputs does this model take", and there is now more than
 * one client asking. FUnrealCanvasRunRequest::Build asks it in order to ROUTE a document's pins; a Canvas
 * characteristic asks it in order to MINT its pins, having no document to read them from. Four
 * declaration styles are live at once and the body template corrects two of them (see
 * BuildSchemaInputs) -- a second reading of that would be a second, worse answer, and the pins it
 * minted would be the ones the router then reports as unroutable.
 */
struct FUnrealCanvasSchemaInput
{
	/** The key the schema body reads. What this value is sent under. */
	FString WireKey;

	/** Names that claim this slot outright, before any type matching. The first is the schema's own
	 *  declared identifier (pin id, image-slot key, or body key), which is what a client with no
	 *  document should name the pin after. */
	TArray<FString> MatchNames;

	FName DataType;

	/** Emitted as an array rather than a scalar. A variadic pin is one even when only one value
	 *  reaches it -- the body template indexes it. */
	bool bArray = false;

	int32 Capacity = 1;

	bool bRequired = false;

	/** Router scratch: the values routed into this slot. Always empty as returned by
	 *  BuildSchemaInputs -- a client planning a pin surface reads the declaration and ignores this. */
	TArray<FString> Values;

	bool HasRoom() const { return Values.Num() < Capacity; }
};

/**
 * Everything needed to dispatch one node, in the shapes the two routes want.
 *
 * The struct is the WIRE SHAPE and nothing more; only its static `Build` knows about canvas
 * documents. A Canvas characteristic fills the same fields straight from its service schema and
 * hands the result to FUnrealCanvasExecutionDriver, which is why the two `To*Json` bodies live here rather
 * than on the coordinator: one wire contract, two builders, and a field added for one of them is a
 * field the other cannot forget.
 */
struct UNREALCANVASCLIENT_API FUnrealCanvasRunRequest
{
	FString CanvasId;
	FString NodeId;

	/** The service schema resolved from the node's model param. Empty means this node is not
	 *  service-dispatched, and Build will have failed with a reason. */
	FString SchemaId;

	/** `params` for the execute body: schema defaults, overridden by the node's own params, plus the
	 *  two the schema body templates always read (`modelId`, `prompt`). Never null after a successful
	 *  Build -- an empty object is a legitimate param set, a null one is a bug that reads as one. */
	TSharedPtr<FJsonObject> Params;

	/** `inputs` for the execute body: media paths under the SCHEMA's input keys. A variadic input
	 *  carries an array even when only one pin feeds it, matching what the web sends. */
	TSharedPtr<FJsonObject> Inputs;

	/** The persist mapping. One entry per output pin that could name an output key; see the note on
	 *  Build about why declaring more than the execution produces is safe. */
	TArray<FUnrealCanvasRunOutputPin> OutputPins;

	/** Connected input pins this request could not route. Empty on a clean build. */
	TArray<FUnrealCanvasRunUnmappedPin> UnmappedPins;

	/** Scope-qualified fields the submit template reads unguarded and this request does not supply
	 *  (`params.durationStr`, `inputs.startFrame`, …). Empty on a clean build. See
	 *  FindUnsuppliedTemplateFields — this is a report, not a refusal, because an unguarded input
	 *  placeholder is legitimately empty on a text-only run. */
	TArray<FString> UnsuppliedTemplateFields;

	/** Opaque to the server, and the whole of what makes attach-on-reopen work: a re-issued request
	 *  only re-attaches to a tracked execution when it carries the same value. Derived from schema id
	 *  + params + inputs, so changing anything about the request makes it a different run. */
	FString Fingerprint;

	bool IsValid() const { return !SchemaId.IsEmpty() && Params.IsValid() && Inputs.IsValid(); }

	/**
	 * Build the request for one node, or fail with a reason fit to show a user.
	 *
	 * `Cache` resolves upstream nodes' results to files on disk. It may be unconfigured -- a node
	 * whose inputs are all text still builds -- but a media pin fed by a node whose result cannot be
	 * resolved is a hard failure, not an omission: dispatching without it would generate from the
	 * prompt alone and look like it worked.
	 *
	 * `External` carries what a parent container wired into this canvas; it is empty for every run
	 * started on a canvas the user is looking at. See FUnrealCanvasExternalInputs.
	 */
	static bool Build(
		const FUnrealCanvasBoardDoc& Doc,
		const FString& CanvasId,
		const FString& NodeId,
		const FUnrealCanvasNodeKindManifest& Manifest,
		const FUnrealCanvasServiceRegistry& Registry,
		const FUnrealCanvasResultCache& Cache,
		const FUnrealCanvasExternalInputs& External,
		FUnrealCanvasRunRequest& OutRequest,
		FText& OutError);

	/**
	 * Which of a schema's submit-template placeholders this params/inputs pair leaves with no value.
	 *
	 * The instrument for a whole class of silent defect, and the one that found the `durationStr` gap:
	 * the server renders a missing whole-placeholder as JSON **null** rather than dropping the key
	 * (`services/template.rs:187`), so a request that fails to supply one still sends, and the provider
	 * either rejects it with an error naming a field no Unreal Canvas code mentions (Veo's `param
	 * "duration_seconds": expected string (enum), got <nil>`) or accepts the null and quietly ignores
	 * the setting. Neither is diagnosable from this side without asking the schema what it reads.
	 *
	 * "Unsupplied" means unguarded and absent: a placeholder inside the engine's one conditional,
	 * `{ "$if": …, "value": … }`, is omitted rather than nulled when its predicate is falsy, so it is
	 * optional by construction and never reported. Returns scope-qualified names (`params.x`,
	 * `inputs.y`), params first, each group sorted.
	 *
	 * Static because the useful question is per-schema and needs no node, no canvas and no server: the
	 * registry sweep in the tests asks it of every schema at once, which is how "Slate cannot dispatch
	 * this model" becomes a number instead of a support ticket.
	 */
	static TArray<FString> FindUnsuppliedTemplateFields(
		const FUnrealCanvasServiceSchema& Schema,
		const TSharedPtr<FJsonObject>& Params,
		const TSharedPtr<FJsonObject>& Inputs);

	/**
	 * The schema's input surface, in the order a value with nothing but a data type should fill it.
	 *
	 * FOUR declaration styles are live at once and no schema uses all of them (`pins`, `imageSlots`,
	 * `splatMetadata.input`, and -- for one schema -- nothing at all), so this reads all of them into
	 * one list and then corrects the list against the submit body template, which is the only part of
	 * a schema that cannot be wrong about itself. Both corrections were measured across the live
	 * registry rather than reasoned about; the details are on the implementation.
	 *
	 * Pure, and public, because a client with no canvas document has the same question: a Canvas
	 * characteristic mints one pin per slot here, which is what makes its pins and this request's
	 * routing agree by construction instead of by two people reading the same schema.
	 */
	static TArray<FUnrealCanvasSchemaInput> BuildSchemaInputs(const FUnrealCanvasServiceSchema& Schema);

	/**
	 * The `params` for one run: schema defaults, then the caller's own value for each DECLARED key,
	 * then the stamps every submit template reads unguarded (`modelId`/`model`, `prompt`, and the
	 * duration axis under both of its names).
	 *
	 * Public for the same reason BuildSchemaInputs is. A Canvas characteristic holds its params in a
	 * property bag and has no node JSON, but "what does an Unreal Canvas request always carry" must have one
	 * answer -- the gap `durationStr` came through the first time was exactly a second assembly that
	 * had not learned about a stamp.
	 *
	 * `Inputs` is the request's `inputs` object, when the caller has one: a `match` aspect ratio
	 * resolves to the offered ratio nearest the first image in it.
	 */
	static TSharedRef<FJsonObject> BuildWireParams(
		const FUnrealCanvasServiceSchema& Schema,
		const TSharedPtr<FJsonObject>& Overrides,
		const FString& Prompt,
		const TSharedPtr<FJsonObject>& Inputs = nullptr);

	/**
	 * The params a node with no overrides of its own would send.
	 *
	 * Exists so the registry sweep can ask FindUnsuppliedTemplateFields about a schema with no node,
	 * no canvas and no server, through the SAME assembly Build uses. An audit that built its own params
	 * would only ever be auditing itself.
	 */
	static TSharedRef<FJsonObject> BuildDefaultWireParams(const FUnrealCanvasServiceSchema& Schema);

	/**
	 * The re-attach key for a request: schema id + params + inputs, canonicalised and hashed.
	 *
	 * Opaque to the server and only ever compared against itself, so it does not have to match the
	 * web's digest -- it has to be stable across editor restarts, which is what the sorted-key
	 * canonical writer is for. Public because a second builder computing it a second way is an
	 * attach-on-reopen that silently never attaches, and nothing would report that.
	 */
	static FString ComputeFingerprint(
		const FString& SchemaId,
		const TSharedPtr<FJsonObject>& Params,
		const TSharedPtr<FJsonObject>& Inputs);

	/**
	 * Everything arriving at one node's input pins, in the document's own order.
	 *
	 * The web resolves each input pin as **live edge → `pins[].value` → baked severed input
	 * (`params._severedInputs`) → nothing** (`src/lib/engine/inputResolution.ts`), and the corpus
	 * leans on all four steps: measured over 339 documents, 41 imageGenerator nodes keep their prompt
	 * on `pins[].value`, 14 keep their whole reference set on an unwired `Image[]` receptacle, every
	 * `llm` node keeps both there, and 48 nodes carry a paste bake. Reading only the wires -- which is
	 * what this did first -- sends an empty prompt and no references for those, and the generation
	 * succeeds anyway, which is what makes it worth stating as a rule rather than an implementation
	 * detail.
	 *
	 * Public and schema-free because the `llm` node has no service schema and needs exactly this. A
	 * second reading of a four-step precedence is a second, differently-wrong precedence.
	 *
	 * Never fails: a pin whose value cannot be resolved comes back with `Values` empty, and what that
	 * MEANS is the caller's to decide -- Build refuses only for a pin the model actually takes.
	 */
	static TArray<FUnrealCanvasResolvedInput> ResolveNodeInputs(
		const FUnrealCanvasBoardDoc& Doc,
		const FString& CanvasId,
		const FString& NodeId,
		const FUnrealCanvasResultCache& Cache,
		const FUnrealCanvasExternalInputs& External);

	/**
	 * What one wire delivers into a pin: a file of the target pin's own media family, or text.
	 *
	 * Public because a container run needs the SAME answer for its own input wires before it can
	 * hand them down, and the rules are not obvious enough to restate: pin-accurate `_outputValues`
	 * first and the whole node's result second, the target pin's data type selecting the file family
	 * rather than position, recorded paths rebased through the cache, and an external input
	 * outranking all of it. A second reading of those rules is a second set of them.
	 *
	 * Both outputs are empty when the upstream has nothing of the wanted family to give.
	 */
	static void ResolveWireValue(
		const FUnrealCanvasBoardDoc& Doc,
		const FString& CanvasId,
		const FUnrealCanvasResultCache& Cache,
		const FUnrealCanvasExternalInputs& External,
		const FString& SourceNodeId,
		const FString& SourcePinId,
		FName TargetDataType,
		FString& OutPath,
		FString& OutText);

	/**
	 * The `/api/services/execute` body. snake_case on the wire, which is this route family's
	 * convention and NOT the canvas document's -- the two meet in this one call.
	 *
	 * The caller mints ExecutionId rather than letting the server do it, because the coordinator
	 * never reads the execute response (it is an SSE stream) and needs a handle to poll for.
	 */
	TSharedRef<FJsonObject> ToExecuteJson(const FString& ExecutionId) const;

	/** Compact JSON for a body. Serialising with no pretty-printing keeps a 14-reference request off
	 *  the wire at four times its size. */
	static FString ToCompactString(const TSharedRef<FJsonObject>& Object);

	/**
	 * The output-key -> pin mapping for a node, from its output pins alone.
	 *
	 * Separated out because it is the part with a rule worth stating: **an execution output key
	 * equals the primary output pin's NAME** in every generator kind (`image`, `video`, `mesh`,
	 * `splat`, `audio`), which is also that pin's data type. So keying by pin name needs no kind
	 * literals at all. Secondary pins (`annotated`, `screenshot`) match no output key and cost
	 * nothing to declare: `persist_result` builds a lookup from this array and iterates the
	 * EXECUTION's outputs, so an entry no output matches is simply never consulted. That is what
	 * lets a caller state the full mapping up front, before it has seen a single output.
	 *
	 * A data-type alias is added for a pin whose name differs from its type, but only when exactly
	 * one output pin could claim that type -- two image-typed pins both claiming `image` would be a
	 * coin flip, and a coin flip here writes the wrong file onto the wrong pin.
	 */
	static TArray<FUnrealCanvasRunOutputPin> MapOutputPins(const TSharedPtr<FJsonObject>& NodeJson);
};
