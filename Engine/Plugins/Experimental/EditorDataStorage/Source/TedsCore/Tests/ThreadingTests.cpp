// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_TESTS

#include "Async/Async.h"
#include "Async/TaskGraphInterfaces.h"
#include "DataStorage/Features.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "Elements/Framework/TypedElementTestColumns.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"

#if WITH_EDITOR
#include "MassEntityEditorSubsystem.h"
#include "TickableEditorObject.h"
#endif

namespace UE::Editor::DataStorage::Tests
{
	// Registers (idempotently) a minimal table used by the threading tests.
	static TableHandle RegisterThreadingTestTable(ICoreProvider* TedsInterface)
	{
		const FName TableName(TEXT("ThreadingReentrancyTestTable"));
		TableHandle Table = TedsInterface->FindTable(TableName);
		if (Table != InvalidTableHandle)
		{
			return Table;
		}

		return TedsInterface->RegisterTable(
			{
				FTestColumnA::StaticStruct(),
				FTestTagColumnA::StaticStruct()
			},
			TableName);
	}

#if WITH_EDITOR
	// The editor tick only dispatches phases to the game thread's local queue when both of these are on. With either
	// off it takes the legacy main-queue path, which has different (known-unsafe) re-entrancy behavior.
	static bool IsEditorLocalQueuePathActive()
	{
		const IConsoleVariable* UseProcessingQueueCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("mass.UseProcessingQueue"));
		const IConsoleVariable* RunPhasesOnLocalQueueCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("mass.Editor.RunPhasesOnLocalQueue"));

		return UseProcessingQueueCVar != nullptr && UseProcessingQueueCVar->GetBool()
			&& RunPhasesOnLocalQueueCVar != nullptr && RunPhasesOnLocalQueueCVar->GetBool();
	}
#endif // WITH_EDITOR

	BEGIN_DEFINE_SPEC(EditorDataStorageThreadingFixture, "Editor.DataStorage.Threading", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
		ICoreProvider* TedsInterface = nullptr;
		TableHandle TestTable = InvalidTableHandle;

		// Set by the tasks queued below. Only ever written and read on the game thread, so they need no
		// synchronization.
		bool bForeignTaskRan = false;
		bool bLocalQueueTaskRan = false;

		// Snapshot of bLocalQueueTaskRan taken at the end of the Mass tick.
		bool bLocalQueueTaskRanDuringTick = false;
	END_DEFINE_SPEC(EditorDataStorageThreadingFixture)

	void EditorDataStorageThreadingFixture::Define()
	{
		BeforeEach([this]()
		{
			TedsInterface = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);
			TestTrue("Test requires a valid TEDS interface", TedsInterface != nullptr);
		});

#if WITH_EDITOR
		// Non-TEDS work serviced mid-tick can re-enter Mass/TEDS and trip guards like the observer lock. The tick
		// prevents that by dispatching phases to the game thread's local queue and pumping only that queue.
		// This checks that the local queue is serviced during a tick. It cannot check the rest: main-queue work is
		// left alone on the legacy path too, and work queued before the tick is consumed by the up-front drain
		// rather than the phase pump. System.Mass.ProcessingPhases.LocalQueueDispatch covers the pump directly.
		It("should pump the game thread's local queue while ticking", [this]()
		{
			if (!IsEditorLocalQueuePathActive())
			{
				AddInfo(TEXT("Skipping: this test requires mass.UseProcessingQueue and mass.Editor.RunPhasesOnLocalQueue to be enabled."));
				return;
			}

			UMassEntityEditorSubsystem* Mass = UMassEntityEditorSubsystem::Get();
			if (Mass == nullptr)
			{
				AddError(TEXT("Test requires the editor Mass subsystem."));
				return;
			}

			bLocalQueueTaskRan = false;
			bLocalQueueTaskRanDuringTick = false;

			// Sampled at the end of the Mass tick rather than after TickObjects returns, so the result reflects only
			// what the Mass tick itself serviced and not what a later tickable might pump.
			const FDelegateHandle PostTickHandle = Mass->GetOnPostTickDelegate().AddLambda([this](float)
			{
				bLocalQueueTaskRanDuringTick = bLocalQueueTaskRan;
			});

			// Deliberately inert. This records that the local queue was pumped and must not touch TEDS, since running
			// mid-tick is exactly the situation TEDS mutations have to stay out of.
			AsyncTask(ENamedThreads::GameThread_Local, [this]()
			{
				bLocalQueueTaskRan = true;
			});

			FTickableEditorObject::TickObjects(-1.f);

			Mass->GetOnPostTickDelegate().Remove(PostTickHandle);

			// Drain the local queue whatever happened, so the task above cannot outlive this fixture.
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread_Local);

			TestTrue("Local-queue work should be serviced during the Mass tick", bLocalQueueTaskRanDuringTick);
		});

		// Best-effort companion, and deliberately not a test of the guarantee: a foreign mutation queued across a tick
		// applies cleanly on either path, so this cannot fail when the guarantee breaks. It only catches the mutation
		// crashing or being dropped.
		It("should apply a foreign game-thread mutation queued across a processing tick", [this]()
		{
			if (TedsInterface == nullptr)
			{
				return;
			}

			if (!IsEditorLocalQueuePathActive())
			{
				AddInfo(TEXT("Skipping: this test requires mass.UseProcessingQueue and mass.Editor.RunPhasesOnLocalQueue to be enabled."));
				return;
			}

			TestTable = RegisterThreadingTestTable(TedsInterface);
			if (TestTable == InvalidTableHandle)
			{
				AddError(TEXT("Could not register the test table."));
				return;
			}

			bForeignTaskRan = false;

			// A row that the foreign task will remove. Bail rather than assert and continue, since everything below
			// would then be operating on a handle already known to be bad.
			const RowHandle Row = TedsInterface->AddRow(TestTable);
			if (Row == InvalidRowHandle)
			{
				AddError(TEXT("Expected a valid row handle."));
				return;
			}

			// Enqueue a foreign game-thread task that mutates TEDS. It lands on the main queue, which the tick
			// deliberately never pumps.
			AsyncTask(ENamedThreads::GameThread, [this, Row]()
			{
				TedsInterface->RemoveRow(Row);
				bForeignTaskRan = true;
			});

			FTickableEditorObject::TickObjects(-1.f);

			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);

			TestTrue("Foreign task should have run once the tick completed", bForeignTaskRan);
			TestFalse("Row should have been removed safely", TedsInterface->IsRowAvailable(Row));

			// No-op when the test passed. Only matters on failure, so a leftover row does not outlive this test in
			// the shared data storage.
			if (TedsInterface->IsRowAvailable(Row))
			{
				TedsInterface->RemoveRow(Row);
			}
		});
#endif // WITH_EDITOR
	}
} // namespace UE::Editor::DataStorage::Tests

#endif // WITH_TESTS
