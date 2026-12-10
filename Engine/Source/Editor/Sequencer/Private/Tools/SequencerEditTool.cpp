// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/SequencerEditTool.h"

void FSequencerEditTool::OnMouseCaptureLost()
{
	DeferAbandonedDragCleanup();
}

void FSequencerEditTool::OnFocusLost(SWidget& OwnerWidget, const FFocusEvent& InFocusEvent)
{
	if (UE::Sequencer::FAbandonedDragCleanup::IsMouseButtonHeld())
	{
		return;
	}

	DeferAbandonedDragCleanup();
}

void FSequencerEditTool::BeginDragInteraction()
{
	// A pending cleanup marks the drag state abandoned. Run its teardown now, before this
	// interaction builds new state the deferred version is no longer allowed to touch.
	if (AbandonedDragCleanup.HasPendingCleanup())
	{
		AbandonedDragCleanup.Cancel();
		CleanupAbandonedDragState();
	}

	AbandonedDragCleanup.BeginDrag();
}

void FSequencerEditTool::DeferAbandonedDragCleanup()
{
	// A voluntary release after a completed drag notifies here too, with nothing to clean
	if (!DelayedDrag.IsSet() && !DragOperation.IsValid())
	{
		return;
	}

	AbandonedDragCleanup.Schedule([this]()
		{
			CleanupAbandonedDragState();
		});
}

void FSequencerEditTool::CleanupAbandonedDragState()
{
	DelayedDrag.Reset();

	// Give the operation its abandon pass, since its OnEndDrag never runs
	if (DragOperation.IsValid())
	{
		DragOperation->OnDragAbandoned();
	}

	DragOperation = nullptr;
	CursorDecorator = nullptr;

	// Stop autoscroll like the voluntary mouse-up path does, or the view keeps scrolling
	// every tick until the next drag
	Sequencer.StopAutoscroll();

	OnAbandonedDragCleanedUp();
}
