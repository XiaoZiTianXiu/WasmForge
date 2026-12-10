// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Ticker.h"
#include "CoreTypes.h"
#include "Tasks/ManualPipe.h"

namespace UE::Tasks
{
	/**
	 * A manually-pumped pipe that also auto-drains on each core ticker tick.
	 *
	 * In steady state, the FTSTicker drains the pipe at the same point each frame
	 * where ExecuteOnGameThread-style deferred work also runs (i.e. "a particular
	 * moment of a frame when interference with other systems is minimal" — see the
	 * comment on ExecuteOnGameThread).
	 *
	 * Owners that need synchronous semantics can still call PumpUntilIdle directly
	 * to force-drain at any time. A typical pattern:
	 *
	 *     class UMySubsystem
	 *     {
	 *         FTickingPipe Work { TEXT("MySubsystem.Work") };
	 *
	 *         void DoLongRunningOperation()
	 *         {
	 *             auto Final = Work.Launch(TEXT("Stage3"), [...](){...},
	 *                 { Stage1, Stage2 });
	 *             while (!Final.IsCompleted())
	 *             {
	 *                 if (Work.PumpUntilIdle() == 0)
	 *                     FPlatformProcess::SleepNoStats(0.0f);
	 *             }
	 *         }
	 *     };
	 *
	 * Lifetime constraints inherited from FManualPipe apply: the pipe must outlive
	 * every task launched into it. The ticker handle is unregistered on destruction.
	 *
	 * NOTE: the ticker is registered with the core ticker, which by convention runs
	 * on the game thread. Auto-drained tasks therefore execute on the game thread.
	 * If you need a different execution thread, prefer FManualPipe and pump it from
	 * the desired thread.
	 */
	class FTickingPipe : public FManualPipe
	{
	public:
		UE_NONCOPYABLE(FTickingPipe);

		explicit FTickingPipe(const TCHAR* InDebugName)
			: FManualPipe(InDebugName)
		{
			TickHandle = FTSTicker::GetCoreTicker().AddTicker(InDebugName, 0.0f,
				[this](float /*DeltaTime*/) -> bool
				{
					this->PumpUntilIdle();
					return true; // keep ticking
				});
		}

		~FTickingPipe()
		{
			FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
		}

	private:
		FTSTicker::FDelegateHandle TickHandle;
	};
}
