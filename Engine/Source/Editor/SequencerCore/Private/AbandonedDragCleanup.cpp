// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AbandonedDragCleanup.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "TimerManager.h"

namespace UE::Sequencer
{

FAbandonedDragCleanup::~FAbandonedDragCleanup()
{
	Cancel();
}

void FAbandonedDragCleanup::BeginDrag()
{
	++Serial;
}

void FAbandonedDragCleanup::Schedule(TFunction<void()> InCleanup)
{
	if (!GEditor)
	{
		return;
	}

	// Both events can fire for one abandon. The last schedule wins so the cleanup runs once.
	Cancel();

	Handle = GEditor->GetTimerManager()->SetTimerForNextTick([this, AbandonedSerial = Serial, Cleanup = MoveTemp(InCleanup)]()
		{
			if (Serial == AbandonedSerial)
			{
				Cleanup();
			}
		});
}

void FAbandonedDragCleanup::Cancel()
{
	if (GEditor && Handle.IsValid())
	{
		GEditor->GetTimerManager()->ClearTimer(Handle);
	}
}

bool FAbandonedDragCleanup::HasPendingCleanup() const
{
	return GEditor && Handle.IsValid() && GEditor->GetTimerManager()->TimerExists(Handle);
}

bool FAbandonedDragCleanup::IsMouseButtonHeld()
{
	return !FSlateApplication::Get().GetPressedMouseButtons().IsEmpty();
}

} // namespace UE::Sequencer
