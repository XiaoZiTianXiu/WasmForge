// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasFileTypes.h"

class FJsonObject;
class FUnrealCanvasResultCache;

/**
 * One entry of a node's version history, as the document records it.
 *
 * Deliberately does not resolve anything: listing what a node has produced is a document question,
 * and a versions strip needs the whole list before it decides which handful of them are worth the
 * disk lookups. Turning one of these into something showable is `FUnrealCanvasNodeResult::Resolve` with
 * the entry's Index.
 */
struct UNREALCANVASCLIENT_API FUnrealCanvasVersionRef
{
	FString Id;

	/** `versions[].type` -- "generation", "snapshot", "import", … Empty when the document omits it. */
	FString Type;

	/** When the version was made, as the document spells it. Displayed, never parsed: the field is a
	 *  JS timestamp in some documents and an ISO string in others, and a strip that mis-parses one of
	 *  them is worse than a strip that shows what is written. */
	FString CreatedAt;

	int32 Index = INDEX_NONE;

	/** True for the one the node is currently showing -- the same answer the node body draws. */
	bool bIsActive = false;
};

/**
 * What a node currently has to show.
 *
 * Resolving this is the whole of "what goes in a node body", and it is deliberately a property of
 * the node's *result* rather than of its kind -- a preview factory is then chosen by what the file
 * is, so a node kind added to the product next month renders with no change to the editor.
 *
 * Split in two on purpose: `FromNodeJson` answers everything the document can answer and touches no
 * disk, which is what makes it testable against the real canvas corpus with no storage configured.
 * `Resolve` adds the cache lookup that finds the actual bytes.
 */
struct UNREALCANVASCLIENT_API FUnrealCanvasNodeResult
{
	/** False when the node has never produced anything. Distinct from "produced something this
	 *  editor cannot show", which is bHasVersion && PrimaryFile.IsEmpty(). */
	bool bHasVersion = false;

	/** `versions[].id` of the version this result describes. */
	FString VersionId;

	/** Its index in `versions[]`. Named for the version being described rather than for the active
	 *  one, because a versions strip resolves versions that are deliberately not active. */
	int32 VersionIndex = INDEX_NONE;

	int32 VersionCount = 0;

	/** True for `type: "snapshot"` -- a subgraph or workflow run, whose deliverable lives on a node
	 *  inside ChildCanvasId rather than in this node's own cache entry. */
	bool bIsSnapshot = false;
	FString ChildCanvasId;

	/**
	 * Mime type of the preview the web UI embedded in the document, or empty.
	 *
	 * The payload itself is deliberately not copied out: these are multi-hundred-kilobyte base64
	 * strings and there are thousands of them in a project. Only the type is kept, because it is
	 * enough to tell "this node has a preview we cannot decode" (they are all `image/webp`, and this
	 * engine has no webp decoder) from "this node has no preview at all".
	 */
	FString InlinePreviewMimeType;

	/** The result's primary deliverable on disk, or empty when nothing resolved. */
	FString PrimaryFile;

	/** Every resolved file, in producer order. PrimaryFile is the first previewable one. */
	TArray<FString> Files;

	/**
	 * The node's content when it is text rather than a file -- a prompt, a constant, an LLM answer.
	 *
	 * Kept beside the files rather than left to the widget because it is the same question ("what
	 * does this node have to show"), and because text nodes are the most common thing on a canvas:
	 * without this half, a demo graph renders its prompts as empty boxes.
	 */
	FString Text;

	/**
	 * True when `Text` came from a param rather than from a version -- the node's `prompt`, `text` or
	 * `value` field.
	 *
	 * Recorded because the two are the same string to a widget and opposite facts to a scheduler. For a
	 * prompt or constant node the param IS the output, which is why the fallback exists at all; for a
	 * generator the param is the node's INPUT, and reading it as content makes every generator on the
	 * canvas look like it has already produced something. Drawing does not care -- both are text worth
	 * showing -- so nothing that paints a node needs to consult this. FUnrealCanvasRunPlan does: it is the
	 * difference between "this upstream can feed the next node" and "this upstream still has to run".
	 */
	bool bTextFromParams = false;

	/**
	 * True when `Files` holds only the node's `sourcePath`/`filePath`/`path` param -- the same
	 * input-versus-output distinction `bTextFromParams` draws, for the file half.
	 *
	 * This one has a second job that flag does not: the param path is a *fallback*, taken only because
	 * nothing else had answered yet, and the result cache answers later. Without a way to tell the
	 * fallback apart from a real deliverable, the two accumulate -- and an input node's one image
	 * becomes two files with two different base names (the blob's `pasted-….png` and the upload's
	 * `<uuid>-<stamp>-pasted-….png`), which the pass strip reads as two passes and offers a picker for.
	 * That was the reported bug: a pasted image showing a second, empty, hash-named selection.
	 */
	bool bFilesFromParams = false;

	EUnrealCanvasMediaKind Kind = EUnrealCanvasMediaKind::Unknown;

	/**
	 * Content hash of PrimaryFile -- the key the asset conversion cache is addressed by, and the only
	 * thing a mesh or splat viewer needs beyond the path.
	 *
	 * Derived here rather than by the viewer because it is a property of which file was chosen, and
	 * because the fallback source is the version metadata, which only the document reader is holding.
	 * See UnrealCanvasBlobHash: empty is a normal answer, and it means "convert nothing", not "convert under
	 * a guessed key" -- a wrong hash names another artifact's cache entry and shows the wrong asset
	 * with full confidence.
	 */
	FString ContentHash;

	/** The single distinct hash in this version's `metadata._contentHashes`, or empty. The fallback
	 *  half of ContentHash, kept because it answers for results in the per-version index tree -- which
	 *  is where every mesh and splat on disk today actually sits. */
	FString MetadataContentHash;

	/**
	 * Point this result at one of its render passes -- Depth instead of Beauty.
	 *
	 * A no-op for an empty id, and for an id no file answers to: a selection can outlive the run that
	 * produced it (a re-run whose passes were renamed), and the honest response is to keep drawing
	 * the result rather than to blank it over a stale preference.
	 *
	 * Implemented by moving the chosen file to the FRONT of `Files` and re-running the primary
	 * selection, rather than by assigning PrimaryFile: everything derived from the choice --
	 * `Kind`, `ContentHash` -- is derived in one place, and a caller that walks `Files` (the versions
	 * strip, the viewers that offer "next image") stays consistent with what the body is showing.
	 */
	void SelectPass(const FString& PassId);

	/**
	 * The pass ids this result carries, in PRODUCER order -- Beauty, Depth, Normal, as the render
	 * emitted them -- and stable no matter which one is selected.
	 *
	 * A separate accessor rather than `ListPassIds(Files)` at the call site because `SelectPass` above
	 * promotes the chosen file to the front of `Files` *on purpose*, and a picker built from `Files`
	 * afterwards therefore re-sorted its own buttons on every click: the pass you just clicked jumped
	 * to position one and the rest shuffled under the cursor, so the second click landed on a different
	 * pass than the one being aimed at. Two correct behaviours, one wrong composition.
	 *
	 * Fixed here rather than by reordering the two lines at each call site, because "call these in the
	 * right order" is a rule that holds until the third caller.
	 */
	TArray<FString> GetPassIds() const;

	/** Producer order, captured by the first `SelectPass` before it promotes anything. Empty until
	 *  then, which is the case where `Files` is still in producer order and answers for itself. */
	TArray<FString> ProducerPassIds;

	/**
	 * The primary file this result WOULD have had, if `Resolve` had to drop it because nothing it named
	 * is on this machine. Empty in every other case, including a node that simply never ran.
	 *
	 * Kept because "produced a result whose bytes are gone" and "produced nothing" are the same absence
	 * to everything downstream, and they are not the same fact: the first is a canvas copied from
	 * another workstation, or a cache someone cleared, and it is worth being able to say so. Nothing
	 * draws from it today -- the presentation layer's "result not found on disk" is already reached by
	 * the absence -- but a diagnostic that has to reconstruct which path went missing has no other way
	 * to ask, and reconstructing it means re-implementing the resolver.
	 */
	FString MissingPrimaryFile;

	/** True when there is a file a viewer could be asked to open.
	 *
	 *  Post-`Resolve`, this also means the file EXISTS: a primary that names nothing on disk is dropped,
	 *  because a viewer handed a dead path draws an empty box and a node-body-sized tile does not show
	 *  the decode error (`UnrealCanvasImagePreviewFactory`), which makes "gone" and "still loading" the same
	 *  picture. `FromNodeJson` makes no such promise -- it has no local knowledge to make it with. */
	bool HasPreviewableFile() const { return !PrimaryFile.IsEmpty(); }

	/** True when there is anything at all to draw. */
	bool HasContent() const { return !PrimaryFile.IsEmpty() || !Text.IsEmpty(); }

	/**
	 * Everything the node's `versions[]` records, oldest first, with the active one flagged.
	 *
	 * Empty for a node that has never produced anything. Document-only and cheap: nothing here
	 * touches disk, so a strip can be laid out before any of it is resolved.
	 */
	static TArray<FUnrealCanvasVersionRef> ListVersions(const TSharedPtr<FJsonObject>& NodeJson);

	/**
	 * Document-only resolution: which version, what type it is, whether the web left a preview
	 * behind. Never touches the filesystem.
	 *
	 * `VersionIndex` of INDEX_NONE means the active version -- the node body's question. A valid
	 * index means that specific version, which is the versions strip's question. One entry point for
	 * both so a strip tile and a node tile cannot disagree about what a version contains.
	 */
	static FUnrealCanvasNodeResult FromNodeJson(
		const TSharedPtr<FJsonObject>& NodeJson,
		int32 VersionIndex = INDEX_NONE);

	/**
	 * Full resolution, adding the on-disk result cache to what the document knows.
	 *
	 * Order: the version's own `files` (present only in a live session -- see FUnrealCanvasResultCache),
	 * then the cache entry for that version, then a media-looking string in the result's
	 * `_outputValues`, then a file-naming param. That last step is why an image input the user
	 * dropped a file on shows its picture despite having never been "run".
	 */
	static FUnrealCanvasNodeResult Resolve(
		const TSharedPtr<FJsonObject>& NodeJson,
		const FString& CanvasId,
		const FUnrealCanvasResultCache& Cache,
		int32 VersionIndex = INDEX_NONE);

	/** Param keys that name a file on disk, in preference order.
	 *
	 *  A key-name convention rather than a per-kind switch, mirroring what the web reads
	 *  (`nodeContentPreview.ts` `extractFromParams`) and what the node factories write. The right
	 *  long-term home is the node-kind manifest, which could declare which param carries a node's
	 *  content; until it does, this list is the honest shared assumption. */
	static const TArray<FString>& GetFileParamKeys();

	/** Param keys that carry a node's text content, in preference order. Same convention, same
	 *  caveat as GetFileParamKeys. */
	static const TArray<FString>& GetTextParamKeys();

private:
	/** Re-derives PrimaryFile and Kind from Files/Text. Called after every step that adds files. */
	void SelectPrimaryFile();
};
