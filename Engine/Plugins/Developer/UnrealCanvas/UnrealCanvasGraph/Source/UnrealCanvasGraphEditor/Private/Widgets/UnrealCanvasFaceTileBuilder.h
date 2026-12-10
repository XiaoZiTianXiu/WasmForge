// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasFaceLayout.h"
#include "Misc/Attribute.h"

class FUnrealCanvasBoardDoc;
class SWidget;

/**
 * Turns one layout leaf into the widget that fills it.
 *
 * Extracted from SUnrealCanvasFace because a leaf renders identically wherever the face is shown -- in a
 * node body, and inside the designer that authors it. A designer that drew its own approximation of
 * a tile would be authoring against a picture of the face rather than the face, and the first thing
 * to drift would be the thing the author is actually judging: how big the tile looks.
 *
 * Knows nothing about arrangement (the solver's job) and nothing about node kinds -- a tile shows
 * whatever its inner node resolved to, through the same preview registry the node body uses.
 */
class FUnrealCanvasFaceTileBuilder
{
public:
	/**
	 * @param InFace         the face being drawn
	 * @param InBodySize     the box the face is drawn into, used ONLY to estimate how large each tile
	 *                       will be -- which is what lets an image preview ask for a mip instead of
	 *                       decoding a 4K original into a 200px hole. The arrangement does not consult it.
	 * @param InParentDoc    the canvas the workflow node itself lives in; only needed to resolve input
	 *                       previews, which show what is wired INTO the node and so live one level up.
	 * @param InParentNodeId the workflow node's id in InParentDoc. Same reason.
	 */
	FUnrealCanvasFaceTileBuilder(
		const FUnrealCanvasFace& InFace,
		FVector2f InBodySize,
		TSharedPtr<FUnrealCanvasBoardDoc> InParentDoc,
		FString InParentNodeId);

	/** The workflow's inner canvas. Tiles render as honest empty states until it arrives. */
	void SetChildDoc(TSharedPtr<FUnrealCanvasBoardDoc> InChildDoc) { ChildDoc = MoveTemp(InChildDoc); }

	/** What the host says these tiles are worth in the live-media pool right now. Passed straight to
	 *  each preview's context and never interpreted here. */
	void SetLiveMediaBonus(TAttribute<int32> InBonus) { LiveMediaBonus = MoveTemp(InBonus); }

	/**
	 * Whether the face's Generate button actually runs the workflow.
	 *
	 * Off by default, and the default is the interesting case: the face designer draws the same tiles
	 * so the author judges the real thing, but a Generate button there sits under the pointer while
	 * tiles are being dragged around, and a stray click would start a billable generation nobody asked
	 * for. The button still occupies its slot either way -- its proportions are the author's -- and
	 * says why it is disabled.
	 */
	void SetRunEnabled(bool bInEnabled) { bRunEnabled = bInEnabled; }

	/**
	 * Called after an input tile writes a param into the child document.
	 *
	 * The host has to rebuild, and not because of the value -- controls read the document live. It is
	 * because one tile's value decides another tile's CONTROL: a model picker's choice re-resolves
	 * every other tile whose target is that generator, turning an aspect-ratio list into a different
	 * list (or a text box). Rebuilding is the host's job rather than this builder's because this
	 * builder does not own the widgets it made, and it must be deferred a tick by whoever handles it --
	 * the callback fires from inside the control that would be destroyed.
	 */
	void SetOnEdited(FSimpleDelegate InOnEdited) { OnEdited = MoveTemp(InOnEdited); }

	/** The content of one tile: a preview, a Generate button, or an honest empty state. */
	TSharedRef<SWidget> MakeLeafWidget(const FUnrealCanvasFaceTileRef& Ref) const;

	/** The inner node's display name for a ref, or empty -- what a designer labels a palette entry
	 *  with, without having to reach into the child document itself. */
	FString DisplayNameFor(const FUnrealCanvasFaceTileRef& Ref) const;

private:
	/** A node tile -- the inner node's result, framed, with the label rules applied. */
	TSharedRef<SWidget> MakeNodeTile(const FUnrealCanvasFaceTile& Tile) const;

	/** The face's Generate button: Run/Stop on the workflow node itself. */
	TSharedRef<SWidget> MakeTriggerTile() const;

	/** A read-only preview of one of the workflow node's own input pins. */
	TSharedRef<SWidget> MakePreviewTile(const FString& PinId) const;

	/**
	 * The editor an INPUT tile puts in place of its preview, or null when the tile has none.
	 *
	 * Null is the common answer for a media input: an image tile's content is acquired rather than
	 * typed, so it keeps the preview it already had. Null also covers every viewer-role tile, a tile
	 * whose inner node is gone, and a document that loaded lossily (which renders the control disabled
	 * rather than absent -- see SUnrealCanvasParamControl -- so this returns a widget in that case).
	 */
	TSharedPtr<SWidget> MakeInputControl(
		const FUnrealCanvasFaceTile& Tile, const TSharedPtr<FJsonObject>& InnerNode) const;

	/** The tile's estimated box, scaled -- the size a preview should decode for. See InBodySize. */
	int32 DesiredDimFor(const FUnrealCanvasFaceTileRef& Ref) const;

	/** The node the parent canvas wires into PinId, or null. */
	TSharedPtr<FJsonObject> FindUpstreamNode(const FString& PinId, FString& OutSourceCanvasId) const;

	FUnrealCanvasFace Face;
	FVector2f BodySize = FVector2f::ZeroVector;

	TSharedPtr<FUnrealCanvasBoardDoc> ParentDoc;
	FString ParentNodeId;
	TSharedPtr<FUnrealCanvasBoardDoc> ChildDoc;

	TAttribute<int32> LiveMediaBonus;

	FSimpleDelegate OnEdited;

	bool bRunEnabled = false;

	/** Leaf sizes solved for BodySize, keyed by FUnrealCanvasFaceTileRef::Key(). Only feeds DesiredDimFor --
	 *  the arrangement is the panel's, solved against the geometry it is actually given. */
	TMap<FString, FVector2f> LeafBoxes;
};
