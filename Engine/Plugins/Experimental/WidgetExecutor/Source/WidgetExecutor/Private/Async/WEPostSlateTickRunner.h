// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"

namespace UE::WidgetExecutor::Private
{
	/**
	 * Runs steps after Slate's tick, once its windows have been ticked and painted, so a step sees the layout the
	 * previous input produced (eg: a text field a widget revealed on focus). Steps never run inside the call that
	 * adds them. A step's input may open a modal window, whose loop ticks Slate: the other steps keep running from
	 * that nested tick, and the step that opened it resumes once the modal closes. A step runs at most once per tick.
	 */
	class FPostSlateTickRunner
	{
	public:
		~FPostSlateTickRunner();

		/** Runs Step after the next Slate tick, and after each one after that until it returns true. Returns an id for Cancel. */
		int32 Add(TFunction<bool()> Step);

		/**
		 * Drops a step that has not finished. No-op once finished. Called from inside the step's own run, it only
		 * keeps the step from running again: that run completes.
		 */
		void Cancel(int32 StepId);

		/** How many steps have not finished. */
		int32 NumPending() const;

		/** Counts the Slate ticks seen while a step was pending, so two readings tell how many frames an action spanned. */
		uint32 GetPassSerial() const
		{
			return LastPassSerial;
		}

	private:
		struct FStep
		{
			int32 Id = INDEX_NONE;

			/** Unset once the step finished or was cancelled. Such entries are removed after the pass. */
			TFunction<bool()> Run;

			/** Set by Cancel, so a step cancelled while it runs is not put back. */
			bool bCancelled = false;

			/** True while the step runs, when its callable is moved out of Run. */
			bool bRunning = false;

			/** The pass that last ran the step, so a pass resuming after a nested one does not run it twice in a tick. */
			uint32 LastRunPass = 0;
		};

		void OnPostTick(float DeltaTime);

		TArray<FStep> Steps;
		int32 NextId = 0;

		/** How many OnPostTick passes are on the stack. Only the outermost removes finished steps. */
		int32 PassDepth = 0;

		/** Counts the passes started, each later than the ones it nests in. */
		uint32 LastPassSerial = 0;
		FDelegateHandle PostTickHandle;
	};

	/**
	 * Wraps OnResolved so the response it receives says how many frames passed since this call, 0 when the action
	 * resolves within the call. A null Runner leaves OnResolved as it is.
	 */
	template <typename DelegateType, typename ResponseType>
	DelegateType CountElapsedFrames(DelegateType OnResolved, const TSharedPtr<FPostSlateTickRunner>& Runner)
	{
		if (!Runner.IsValid())
		{
			return OnResolved;
		}

		return DelegateType::CreateLambda(
			[OnResolved = MoveTemp(OnResolved), WeakRunner = Runner.ToWeakPtr(), StartSerial = Runner->GetPassSerial()](const ResponseType& Response)
			{
				ResponseType Counted = Response;
				if (const TSharedPtr<FPostSlateTickRunner> PinnedRunner = WeakRunner.Pin())
				{
					Counted.ElapsedFrames = static_cast<int32>(PinnedRunner->GetPassSerial() - StartSerial);
				}
				OnResolved.ExecuteIfBound(Counted);
			});
	}
}
