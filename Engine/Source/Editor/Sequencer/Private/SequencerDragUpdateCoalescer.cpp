// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerDragUpdateCoalescer.h"
#include "CoreGlobals.h"
#include "Editor.h"
#include "TimerManager.h"

namespace UE::Sequencer
{

FDragUpdateFlushScheduler::~FDragUpdateFlushScheduler()
{
	CancelFlush();
}

bool FDragUpdateFlushScheduler::ShouldApplyInline()
{
	if (LastInlineApplyFrame == GFrameCounter)
	{
		return false;
	}

	LastInlineApplyFrame = GFrameCounter;
	CancelFlush();

	return true;
}

void FDragUpdateFlushScheduler::ScheduleFlush(TFunction<void()> InFlushFunction)
{
	if (!GEditor)
	{
		return;
	}

	const TSharedRef<FTimerManager> TimerManager = GEditor->GetTimerManager();

	// Already armed, keep the original delegate. The caller supplies it the newest state when it fires.
	if (TimerManager->IsTimerActive(FlushTimerHandle))
	{
		return;
	}

	// A near zero rate fires on the next timer tick. The token is the scheduler's, so a fire after it died runs nothing.
	TimerManager->SetTimer(FlushTimerHandle
		, FTimerDelegate::CreateLambda([WeakToken = TWeakPtr<int32>(LifetimeToken), FlushFunction = MoveTemp(InFlushFunction)]()
			{
				if (WeakToken.IsValid())
				{
					FlushFunction();
				}
			})
		, KINDA_SMALL_NUMBER
		, /*bInLoop=*/false);
}

void FDragUpdateFlushScheduler::CancelFlush()
{
	// Without GEditor the timer manager is gone and any armed timer died with it
	if (GEditor)
	{
		GEditor->GetTimerManager()->ClearTimer(FlushTimerHandle);
	}
}

bool FDragUpdateFlushScheduler::IsFlushArmed() const
{
	return GEditor && GEditor->GetTimerManager()->IsTimerActive(FlushTimerHandle);
}

void FDragUpdateFlushScheduler::Reset()
{
	CancelFlush();
	LastInlineApplyFrame.Reset();
}

} // namespace UE::Sequencer
