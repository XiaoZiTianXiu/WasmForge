// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasNodeKindManifest.h"

class FJsonObject;

/**
 * Minting a node: turn a node kind into the JSON a canvas document stores.
 *
 * The claim this module has to earn is narrow and total -- **a node created here must be
 * indistinguishable from a node created in the web UI**. Not "close enough to render": a canvas is
 * a shared file, and a node minted with a missing key, a different default or a guid where the web
 * writes a literal is a node the other client quietly mishandles. `activeVersionIndex` absent means
 * a version strip that starts nowhere; an `annotated` pin with a guid id reads as an ordinary image
 * output and shows up twice in the maximize pass strip.
 *
 * What makes that claim keepable is that nothing here knows a node kind. Every fact comes from
 * FUnrealCanvasNodeKind, and that struct is parsed from an artifact the web generates by *calling its own
 * factory* (`createNodeByKind`, via `npm run gen:node-kinds`). So this is not a reimplementation of
 * the web factory that has to be kept in step -- it is a transcription of that factory's output,
 * and a kind added on the other side arrives here with no C++ change at all. The only C++ knowledge
 * is the envelope every node shares, which is asserted against the real corpus in
 * UnrealCanvasNodeMintTests.
 *
 * Headless (no Slate, no EdGraph, no server), so the rules are testable without an editor.
 */
namespace UnrealCanvasNodeMint
{
	/**
	 * A fresh Unreal Canvas id: a lowercase hyphenated guid, matching what `uuid` mints on the web side.
	 *
	 * Public because a node is not the only thing that needs one -- growing a bundle member pin
	 * (UnrealCanvasBundlePorts::GrowMember) mints an id for it, and the id CONVENTION is the thing that must
	 * not have a second opinion. `FGuid::ToString()` defaults to unhyphenated uppercase, so a caller
	 * reaching for the obvious engine call writes a string the web reads as a different shape of id.
	 */
	UNREALCANVASCLIENT_API FString NewId();

	/**
	 * One pin entry as JSON, in the shape the web writes it -- key order, the always-present
	 * `promoted`/`hidden` pair, and the present-only-when-set rest.
	 *
	 * Public for the same reason `NewId` is: a node's initial surface is not the only thing that mints
	 * pins. A model change adds the conditioning pins the newly chosen schema declares
	 * (UnrealCanvasSchemaPins), and a pin built by hand there would differ from a pin built by the factory
	 * here in exactly the small ways -- an omitted `hidden`, a missing `systemManaged` -- that make one
	 * client's document look hand-edited to the other. `Pin.Id` empty mints a fresh id.
	 */
	UNREALCANVASCLIENT_API TSharedRef<FJsonObject> MintPin(const FUnrealCanvasManifestPin& Pin);

	/** What minting one node produced. */
	struct FMintedNode
	{
		/** The node entry, ready for UnrealCanvasBoardEdits::InsertNode. Null on failure. */
		TSharedPtr<FJsonObject> NodeJson;

		/** The node's freshly minted id, for selecting it once it is in the graph. */
		FString NodeId;

		/**
		 * Child canvases this node's params now reference, which DO NOT EXIST YET.
		 *
		 * A container node is a pointer, and minting one only mints the pointer -- the canvas it names
		 * has to be created before the node is any use, and this is the caller's list of what to create.
		 * Empty for every non-container kind, which is nearly all of them. Ignoring it produces a
		 * container that opens onto nothing in both UIs, so it is returned rather than logged.
		 */
		TArray<FString> ChildCanvasIds;

		bool IsValid() const { return NodeJson.IsValid(); }
	};

	/**
	 * Mint a node of `Kind` at a position.
	 *
	 * `NameOverride` is for paste and duplicate, which carry the original's title; empty takes the
	 * kind's default name (which is legitimately empty for some kinds -- a reroute has no title).
	 */
	UNREALCANVASCLIENT_API FMintedNode MakeNode(
		const FUnrealCanvasNodeKind& Kind, int32 X, int32 Y, const FString& NameOverride = FString());

	/**
	 * Re-mint an existing node entry under fresh ids: a new node id, and a new id for every pin whose
	 * id this kind does not fix. Used by duplicate and paste.
	 *
	 * **A duplicate keeps its results and versions.** That is the web's rule and it is deliberate, not
	 * an oversight -- the reasoning is in ClearTransientRunState. What it sheds is the run (status,
	 * progress, timings, error) and whatever `DuplicationPolicy` says a copy must not inherit.
	 *
	 * Takes the kind as well as the node because only the kind can say which pin ids are literals the
	 * app looks up by value and which are per-node guids -- the node itself cannot tell you, both are
	 * just strings in it. A kind the manifest does not name (an older document, a kind from a newer
	 * build) re-mints every pin id, which is the safe direction: a duplicated node that lost a
	 * semantic pin id is visibly broken, where one that KEPT a per-node id collides silently with its
	 * original and makes edges ambiguous.
	 *
	 * `OutPinIdRemap` receives old-id -> new-id for every pin that changed, which is what lets a
	 * multi-node paste rebuild the edges between the pasted nodes.
	 *
	 * **REFUSES a container kind**, filling OutRefusal, and that is a real gap rather than a rule.
	 * Duplicating a container means duplicating the canvas tree it points at -- the web walks it
	 * transitively and deep-copies every canvas, keeping the inner node ids and changing only the
	 * canvas ids. That needs document reads and writes, which this headless module has no way to do,
	 * and the two answers available without them are both wrong in ways a user would not see coming:
	 * sharing the child canvas makes edits to the copy silently edit the original, and minting a new
	 * canvas id without creating the canvas leaves a container that opens onto nothing. Declining is
	 * the only honest third option. Lifting it belongs in the command layer, which has a container.
	 */
	UNREALCANVASCLIENT_API FMintedNode Reminted(
		const TSharedPtr<FJsonObject>& NodeJson,
		const FUnrealCanvasNodeKind* Kind,
		const TMap<FString, EUnrealCanvasDuplicationVerb>& DuplicationPolicy,
		int32 X,
		int32 Y,
		TMap<FString, FString>& OutPinIdRemap,
		FText& OutRefusal);

	/**
	 * Should a creation palette offer this kind?
	 *
	 * Three manifest facts, no kind names: `hidden` (the web hides it from its own creation surfaces),
	 * `manualCreationOnly` (a kind only a human can configure into a working state -- the string is
	 * the reason), and a factory error (the web's own factory cannot build one standalone, so there is
	 * nothing to mint). `hiddenSettingGated` is deliberately NOT consulted: that flag says the web's
	 * `hidden` is a Settings toggle's current state rather than a fixed fact, and a native palette
	 * reading a manifest baked under default settings should respect the default.
	 */
	UNREALCANVASCLIENT_API bool IsCreatable(const FUnrealCanvasNodeKind& Kind);
}
