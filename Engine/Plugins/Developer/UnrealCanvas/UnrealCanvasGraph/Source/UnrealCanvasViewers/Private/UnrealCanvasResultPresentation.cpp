// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasResultPresentation.h"

#include "UnrealCanvasFileTypes.h"
#include "UnrealCanvasNodeResult.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "UnrealCanvasResultCache.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasResultPresentation"

namespace
{
	/** True when the context is already aimed at something a still-image viewer can open. */
	bool IsAimedAtStill(const FUnrealCanvasPreviewContext& Context)
	{
		const FString Extension = Context.FileExtension.IsEmpty()
			? UnrealCanvasFileTypes::GetExtension(Context.AbsoluteFilePath)
			: Context.FileExtension.ToLower();

		return UnrealCanvasFileTypes::KindFromExtension(Extension) == EUnrealCanvasMediaKind::Image;
	}

	/**
	 * The same context aimed at the result's poster frame instead of at its deliverable.
	 *
	 * Done here rather than by each host so that "what does a thumbnail-sized hole show" has one
	 * answer: the summary grid needs it today, and the versions strip and any future contact sheet
	 * need exactly the same thing. An empty path is the honest outcome for a result with no recorded
	 * still -- every factory then declines and the caller draws its own placeholder, which is what the
	 * web's cell does when it cannot resolve an image either.
	 */
	FUnrealCanvasPreviewContext AimAtStill(
		const FUnrealCanvasPreviewContext& Context,
		const FString& VersionId,
		EUnrealCanvasStillState* OutState = nullptr)
	{
		FUnrealCanvasPreviewContext Still = Context;

		Still.AbsoluteFilePath = FUnrealCanvasResultCache::Get().FindStillImage(
			Context.CanvasId, Context.NodeId, VersionId, OutState);
		Still.FileExtension = UnrealCanvasFileTypes::GetExtension(Still.AbsoluteFilePath);
		Still.OutputType = UnrealCanvasFileTypes::ToString(UnrealCanvasFileTypes::KindFromExtension(Still.FileExtension));

		// The hash addresses the deliverable, not a picture of it. Left in place it would hand a mesh
		// viewer a conversion-cache key for an artifact the path no longer names.
		Still.ContentHash.Reset();

		// So does the text: it is the node's own prompt, kept for a result that has nothing else to
		// show. Left in place, a video with no recorded poster frame would fall past the image factory
		// to the last-resort text one and print its prompt into a thirty-pixel tile, where the web
		// draws the node's letter.
		Still.Text.Reset();

		return Still;
	}
}

namespace UnrealCanvasResultPresentation
{
	FPresentation Present(const FUnrealCanvasPreviewContext& Context, const FUnrealCanvasNodeResult& Result)
	{
		FPresentation Out;

		// A still-only hole never sees the deliverable itself unless the deliverable is a picture.
		//
		// The test is whether that deliverable is a FILE, not whether the result carries text: almost
		// every result does, because FUnrealCanvasNodeResult falls back to the node's own prompt param when a
		// version records no text of its own. A text-shaped exemption therefore spared exactly the
		// generators it should have caught -- a video node with a prompt kept its decoder -- which is
		// what put "cannot decode video" back into a summary-grid cell. A result whose deliverable
		// really IS text has no file at all, and that one is exempt: text is a still by nature, costs
		// nothing to draw, and reading a prompt in a cell is the whole reason the cell is there.
		//
		// By pointer so the common path -- every node body on the canvas -- copies nothing.
		FUnrealCanvasPreviewContext StillContext;
		const FUnrealCanvasPreviewContext* Effective = &Context;
		if (Context.bStillOnly && !Context.AbsoluteFilePath.IsEmpty() && !IsAimedAtStill(Context))
		{
			StillContext = AimAtStill(Context, Result.VersionId);
			Effective = &StillContext;
		}

		if (const TSharedPtr<IUnrealCanvasPreviewWidgetFactory> Factory =
				FUnrealCanvasPreviewWidgetRegistry::Get().FindFactory(*Effective))
		{
			Out.Factory = Factory;
			Out.Widget = Factory->MakePreview(*Effective);
			return Out;
		}

		// Everything below explains the *result*, so it reads the original context: a still-only hole
		// that found no poster frame is still showing a video, and "no viewer for .jpg" would name a
		// file that was never the point.

		// ── Nothing to show. Say why, but only when the reason is actionable. ────
		if (!Result.bHasVersion)
		{
			// A node that has never run is not a problem, and a notice in every one of them turns a
			// working canvas into a wall of complaints.
			if (Result.MissingPrimaryFile.IsEmpty())
			{
				return Out;
			}

			// Never ran, but it does name a file: an image input pointed at something since moved or
			// deleted, or a canvas copied from a machine where that path meant something. Worth saying,
			// and easy to lose -- the resolver's prune is what makes this branch reachable at all, and
			// without it the node simply falls silent. Before the prune the dead path claimed an image
			// viewer and drew an empty box; after it, and without this, the node would draw nothing.
			// Both of those read as "still loading", which is the report the prune exists to answer, so
			// pruning without saying so would have moved the bug rather than fixed it.
			Out.Reason = LOCTEXT("SourceFileMissing", "source file not found");
			return Out;
		}

		const FUnrealCanvasResultCache& Cache = FUnrealCanvasResultCache::Get();
		if (!Cache.IsConfigured())
		{
			// Distinct from "missing": the roots have not arrived from the server yet, so no lookup has
			// actually failed. Reporting this as a missing result would send someone hunting for a file
			// that is exactly where it should be.
			Out.Reason = LOCTEXT("StorageUnresolved", "resolving storage…");
			return Out;
		}

		// Checked ahead of the snapshot case, which it would otherwise hide. A subgraph's tile in the web
		// UI is drawn from exactly this inline preview, so "subgraph result" would be a true statement
		// that names the wrong cause -- the node is blank because of the decoder, not because it is a
		// subgraph, and only one of those two is something anyone can act on.
		if (!Result.InlinePreviewMimeType.IsEmpty() && !Result.HasContent())
		{
			// The WebP gap, made visible rather than mysterious: the web UI draws these from an inline
			// data URL this engine has no decoder for. Naming the type turns "the native UI is broken"
			// into a specific, fixable statement.
			Out.Reason = FText::Format(
				LOCTEXT("InlineOnlyPreview", "preview is {0} (no in-engine decoder)"),
				FText::FromString(Result.InlinePreviewMimeType));
			return Out;
		}

		if (Result.bIsSnapshot)
		{
			// A subgraph/workflow run's deliverable lives on a node inside the child canvas, and this
			// snapshot carries no preview of its own. Saying so beats an empty box that looks like a
			// failed render.
			Out.Reason = LOCTEXT("SnapshotBody", "subgraph result");
			return Out;
		}

		if (Result.HasPreviewableFile())
		{
			const FString Extension = Context.FileExtension.IsEmpty() ? TEXT("?") : Context.FileExtension;
			Out.Reason = FText::Format(
				LOCTEXT("NoViewerForType", "no viewer for .{0}"), FText::FromString(Extension));
			return Out;
		}

		// Has a version, no file, no inline preview: the result did not resolve on disk. That is the
		// cache-evicted / produced-on-another-machine case, and it is worth saying out loud.
		Out.Reason = LOCTEXT("ResultNotOnDisk", "result not found on disk");
		return Out;
	}

	FUnrealCanvasStandInFactory MakeSlotStandInFactory(const FUnrealCanvasPreviewContext& Context)
	{
		// Captured by value: the viewer that runs this may outlive the context, and will certainly run
		// it on a later frame than the one it was built on.
		return [Context]() -> FUnrealCanvasStandIn
		{
			FUnrealCanvasStandIn Out;

			// The context's own version rather than a result's, because there is no result here -- and
			// they are the same string wherever the context came from `FromNodeResult`, which is
			// everywhere a heavy viewer is built. A hand-made context that left it empty resolves
			// nothing, which is the correct answer for a viewer nobody can name a version for.
			EUnrealCanvasStillState State = EUnrealCanvasStillState::None;
			FUnrealCanvasPreviewContext Still = AimAtStill(Context, Context.VersionId, &State);

			// Pending is passed straight through rather than being turned into a timer here: the two
			// viewers that ask are already polling once a second for the slot they were refused, so
			// they have a clock and this does not need one.
			Out.bPending = State == EUnrealCanvasStillState::Pending;

			if (Still.AbsoluteFilePath.IsEmpty())
			{
				return Out;
			}

			// Belt and braces on top of `AimAtStill`'s retargeting. That function aims the *path* at a
			// poster frame, which is enough for the registry to pick the image factory -- but a
			// stand-in that somehow reached a heavy factory would take a slot to cover for a viewer
			// that could not get one, which is a livelock rather than a wrong picture. Saying so in
			// the context is cheaper than trusting the path.
			Still.bStillOnly = true;
			Still.bAllowLiveMedia = false;
			Still.bAllowNavigation = false;
			Still.LiveMediaBonus = TAttribute<int32>();

			Out.Widget = FUnrealCanvasPreviewWidgetRegistry::Get().MakePreview(Still);
			return Out;
		};
	}
}

#undef LOCTEXT_NAMESPACE
