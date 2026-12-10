// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/WEPostSlateTickRunner.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/ScopeExit.h"

namespace UE::WidgetExecutor::Private
{
	FPostSlateTickRunner::~FPostSlateTickRunner()
	{
		if (PostTickHandle.IsValid() && FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().OnPostTick().Remove(PostTickHandle);
		}
	}

	int32 FPostSlateTickRunner::Add(TFunction<bool()> Step)
	{
		const int32 StepId = NextId++;
		Steps.Add(FStep{ StepId, MoveTemp(Step) });
		if (!PostTickHandle.IsValid())
		{
			PostTickHandle = FSlateApplication::Get().OnPostTick().AddRaw(this, &FPostSlateTickRunner::OnPostTick);
		}
		return StepId;
	}

	void FPostSlateTickRunner::Cancel(int32 StepId)
	{
		/**
		 * Cleared rather than removed, since this may run from inside a step during OnPostTick's pass. The step is
		 * moved out and destroyed last: destroying it can release input it holds, whose handlers may add steps and
		 * reallocate the array.
		 */
		TFunction<bool()> Dropped;
		for (FStep& Step : Steps)
		{
			if (Step.Id == StepId)
			{
				Step.bCancelled = true;
				Dropped = MoveTemp(Step.Run);
				Step.Run.Reset();
				break;
			}
		}
	}

	int32 FPostSlateTickRunner::NumPending() const
	{
		// A finished or cancelled step keeps its entry until the outermost pass removes it. A running one has its callable moved out.
		int32 Count = 0;
		for (const FStep& Step : Steps)
		{
			Count += (Step.Run || (Step.bRunning && !Step.bCancelled)) ? 1 : 0;
		}
		return Count;
	}

	void FPostSlateTickRunner::OnPostTick(float /*DeltaTime*/)
	{
		/**
		 * A step whose input opens a modal window lands back here from the modal's own tick. Entries are only
		 * removed by the outermost pass, so every pass on the stack can keep indexing the array, which only grows.
		 */
		++PassDepth;
		ON_SCOPE_EXIT
		{
			--PassDepth;
		};

		// Steps added by a running step wait for the next tick, so a step never runs in the frame that added it.
		const uint32 PassSerial = ++LastPassSerial;
		const int32 NumToRun = Steps.Num();
		for (int32 Index = 0; Index < NumToRun; ++Index)
		{
			// Already run by a pass nested in this one, so it waits for the next tick.
			if (Steps[Index].LastRunPass > PassSerial)
			{
				continue;
			}
			Steps[Index].LastRunPass = PassSerial;

			// Moved out first: the step may add steps, reallocating the array under a reference.
			TFunction<bool()> Run = MoveTemp(Steps[Index].Run);
			if (!Run)
			{
				continue;
			}

			Steps[Index].bRunning = true;
			const bool bFinished = Run();
			Steps[Index].bRunning = false;
			if (!bFinished && !Steps[Index].bCancelled)
			{
				Steps[Index].Run = MoveTemp(Run);
			}
		}

		if (PassDepth > 1)
		{
			return;
		}

		Steps.RemoveAll([](const FStep& Step) { return !Step.Run; });
		if (Steps.IsEmpty())
		{
			FSlateApplication::Get().OnPostTick().Remove(PostTickHandle);
			PostTickHandle.Reset();
		}
	}
}
