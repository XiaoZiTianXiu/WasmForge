// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class IUnrealCanvasPreviewWidgetFactory;
class SWidget;
struct FUnrealCanvasNodeResult;
struct FUnrealCanvasPreviewContext;

/**
 * One answer from a stand-in factory: a widget, or "not yet".
 *
 * The three-way answer exists because resolving a poster frame is no longer purely a disk probe. Two
 * thirds of recorded thumbnails are WebP, which UE cannot decode, so the result cache hands those to
 * the server and the picture lands a moment later -- see `EUnrealCanvasStillState`. A caller that reads
 * a null widget as "there is nothing" and stops asking would miss every one of them, and that is the
 * majority case rather than the corner.
 */
struct FUnrealCanvasStandIn
{
	/** Null when there is nothing to draw -- either nothing recorded, or not yet. */
	TSharedPtr<SWidget> Widget;

	/**
	 * True when a picture may still appear. The caller must ask again rather than caching this answer;
	 * false means the question is settled, whether or not a widget came back.
	 */
	bool bPending = false;
};

/** Deferred "what should this viewer draw instead of itself" -- see MakeSlotStandInFactory. */
using FUnrealCanvasStandInFactory = TFunction<FUnrealCanvasStandIn()>;

/**
 * What a result looks like on screen: the viewer for it, or -- when there is no viewer -- the reason,
 * in words a person can act on.
 *
 * This is one function rather than a branch at each call site because "why is this box empty" has to
 * be answered identically wherever a result is shown. A node tile and a maximized view that disagreed
 * about whether a result was missing, undecodable or simply never generated would send someone
 * hunting for the wrong problem, and the two chains would drift the first time either was touched.
 */
namespace UnrealCanvasResultPresentation
{
	/** A preview and, when it offers navigation, the factory that made it. */
	struct UNREALCANVASVIEWERS_API FPresentation
	{
		/** Null when nothing can be shown; Reason then says why (and may itself be empty when the
		 *  honest answer is "this node has simply never run", which is not worth saying out loud). */
		TSharedPtr<SWidget> Widget;

		/** Kept so the host can ask for the widget's navigation face -- see IUnrealCanvasPreviewWidgetFactory. */
		TSharedPtr<IUnrealCanvasPreviewWidgetFactory> Factory;

		FText Reason;
	};

	/**
	 * Resolves a context into something showable.
	 *
	 * `Result` must be the one `Context` was built from: the context carries what a viewer needs, the
	 * result carries what the *explanation* needs (whether a version exists at all, whether the web
	 * left an undecodable inline preview, whether this is a subgraph snapshot).
	 */
	UNREALCANVASVIEWERS_API FPresentation Present(
		const FUnrealCanvasPreviewContext& Context,
		const FUnrealCanvasNodeResult& Result);

	/**
	 * A lazy still for a heavy viewer to draw in its own place while the live-media pool has refused
	 * it -- the same poster frame a still-only hole gets, from the same code.
	 *
	 * This is what keeps a capped pool honest. The cap is not a bug and it is not temporary: a face of
	 * sixteen splats cannot mount sixteen viewports, so on any crowded canvas some tiles will always be
	 * standing down, and until now each of those tiles said "3D preview paused (8 viewer limit)" over
	 * an empty box. At tile size that reads as "this one never loaded" -- which is exactly how it was
	 * reported -- and it is a regression against the web, whose cell falls back to the static thumbnail
	 * and says nothing at all (`WorkflowCell.tsx`: "while deselected (or the shared slot pool is full)
	 * they fall back to the static thumbnail / type icon").
	 *
	 * A **closure**, and lazy, for two reasons. Lazy because most viewers are never refused, and
	 * resolving a still parses the version entry and spills a jpeg the first time it is asked -- work
	 * no canvas should do for tiles that are about to run anyway. A closure because the alternative is
	 * handing each viewer its canvas and version id so it can call back into this namespace, and a
	 * viewport that knows what a canvas is has the dependency the wrong way round: the factory holds
	 * the context, so let the factory hold the question too.
	 *
	 * Returns a null widget when the result recorded no still -- an honest outcome, not a failure, and
	 * the caller then keeps its caption.
	 */
	UNREALCANVASVIEWERS_API FUnrealCanvasStandInFactory MakeSlotStandInFactory(
		const FUnrealCanvasPreviewContext& Context);
}
