// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassEntityEditorSubsystem.h"
#include "MassEntityManager.h"
#include "MassEntitySettings.h"
#include "TickableEditorObject.h"
#include "Async/TaskGraphInterfaces.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassEntityEditorSubsystem)

namespace UE::Mass
{
static bool bRunEditorPhasesOnLocalQueue = true;
static FAutoConsoleVariableRef CVarRunEditorPhasesOnLocalQueue(
	TEXT("mass.Editor.RunPhasesOnLocalQueue"),
	bRunEditorPhasesOnLocalQueue,
	TEXT("When true (default), the editor Mass tick runs its phases on the game thread's local task queue and pumps "
		"only that queue, so work on the main queue is not serviced during the tick, not even between phases. Work "
		"on the local queue is run, including anything other systems left there. Only has an effect while "
		"mass.UseProcessingQueue is true."),
	ECVF_Default);

struct FMassEditorPhaseTickTask
{
	FMassEditorPhaseTickTask(const TSharedRef<FMassProcessingPhaseManager>& InPhaseManager, const EMassProcessingPhase InPhase, const float InDeltaTime, const ENamedThreads::Type InDesiredThread)
		: PhaseManager(InPhaseManager)
		, Phase(InPhase)
		, DeltaTime(InDeltaTime)
		, DesiredThread(InDesiredThread)
	{
	}

	static TStatId GetStatId()
	{
		RETURN_QUICK_DECLARE_CYCLE_STAT(FMassEditorPhaseTickTask, STATGROUP_TaskGraphTasks);
	}

	// Non-static so the tick can pick the main or local queue per tick. See mass.Editor.RunPhasesOnLocalQueue.
	ENamedThreads::Type GetDesiredThread() const { return DesiredThread; }
	static ESubsequentsMode::Type GetSubsequentsMode() { return ESubsequentsMode::TrackSubsequents; }

	void DoTask(ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FMassEditorPhaseTickTask);

		PhaseManager->TriggerPhase(Phase, DeltaTime, MyCompletionGraphEvent, CurrentThread);
	}
private:
	const TSharedRef<FMassProcessingPhaseManager> PhaseManager;
	const EMassProcessingPhase Phase = EMassProcessingPhase::MAX;
	const float DeltaTime = 0.f;
	const ENamedThreads::Type DesiredThread = ENamedThreads::GameThread;
};

struct FMassEditorTickFunction : FTickableEditorObject
{
	FMassEditorTickFunction(UMassEntityEditorSubsystem& InOwner)
		: Owner(InOwner)
	{}

	//** FTickableEditorObject Interface
	virtual void Tick(float DeltaTime) override
	{
		Owner.Tick(DeltaTime);
	}

	virtual ETickableTickType GetTickableTickType() const override 
	{ 
		return ETickableTickType::Always; 
	}

	virtual TStatId GetStatId() const override
	{
		RETURN_QUICK_DECLARE_CYCLE_STAT(FMassEditorTickFunction, STATGROUP_Tickables);
	}
	//~ END FTickableEditorObject Interface

	UMassEntityEditorSubsystem& Owner;
};

} // namespace UE::Mass

//-----------------------------------------------------------------------------
// UMassEntityEditorSubsystem
//-----------------------------------------------------------------------------
UMassEntityEditorSubsystem::UMassEntityEditorSubsystem()
	: EntityManager(MakeShareable(new FMassEntityManager(this)))
	// we explicitly configure FMassProcessingPhaseManager to be in Editor mode since in this context we will not
	// get a valid UWorld to deduce that - this subsystem runs for the editor itself, not for worlds loaded in the editor. 
	, PhaseManager(new FMassProcessingPhaseManager(EProcessorExecutionFlags::Editor))
{

}

UMassEntityEditorSubsystem::~UMassEntityEditorSubsystem()
{
	if (EditorTickFunction)
	{
		UE_LOGF(LogMass, Warning, "UMassEntityEditorSubsystem::EditorTickFunction still valid in the destructor indicating that UMassEntityEditorSubsystem::Deinitialize had not been called");
		StopAndCleanUp();
	}
}

UMassEntityEditorSubsystem* UMassEntityEditorSubsystem::Get()
{
	return GEngine ? GEngine->GetEngineSubsystem<UMassEntityEditorSubsystem>() : nullptr;
}

void UMassEntityEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	UMassEntitySettings* Settings = GetMutableDefault<UMassEntitySettings>();
	check(Settings);
	if (Settings->IsInitialized2())
	{
		InitializeMassInternals();
	}
	else
	{
		OnSettingsInitializedHandle = Settings->GetOnInitialized().AddUObject(this, &UMassEntityEditorSubsystem::InitializeMassInternals);
	}

	Super::Initialize(Collection);
}

void UMassEntityEditorSubsystem::Deinitialize()
{
	StopAndCleanUp();
	Super::Deinitialize();
}

bool UMassEntityEditorSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
#if WITH_EDITOR
	return true;
#else
	return false;
#endif
}

void UMassEntityEditorSubsystem::InitializeMassInternals()
{
	// Note that since this is a raw pointer we need to remember to delete it once we're done. It's now done in both 
	// Deinitialize and the destructor (in case Deinitialize call is missed in an unexpected circumstances).
	// Originally we wanted to use a TUniquePtr, but it would require to define the UE::Mass::FMassEditorTickFunction type 
	// in the header file.
	EditorTickFunction = new UE::Mass::FMassEditorTickFunction(*this);

	FMassEntityManagerStorageInitParams InitParams;
	InitParams.Emplace<FMassEntityManager_InitParams_Concurrent>(
		FMassEntityManager_InitParams_Concurrent
		{
			.MaxEntityCount = 1llu << 28,
			.MaxEntitiesPerPage = 1 << 16
		});
	EntityManager->Initialize(InitParams);

	// set up ProcessingPhasesConfig
	UMassEntitySettings* Settings = GetMutableDefault<UMassEntitySettings>();
	check(Settings);
	TConstArrayView<FMassProcessingPhaseConfig> MainPhasesConfig = Settings->GetProcessingPhasesConfig();
	for (int PhaseIndex = 0; PhaseIndex < (int)EMassProcessingPhase::MAX; ++PhaseIndex)
	{
		ProcessingPhasesConfig[PhaseIndex] = MainPhasesConfig[PhaseIndex];
	}

	PhaseManager->Initialize(*this, ProcessingPhasesConfig);

	PhaseManager->SetBlockMainThreadDuringProcessing(true);

	PhaseManager->Start(EntityManager);
}

void UMassEntityEditorSubsystem::StopAndCleanUp()
{
	if (EditorTickFunction)
	{
		delete EditorTickFunction;
		EditorTickFunction = nullptr;
	}

	PhaseManager->Stop();

	if (OnSettingsInitializedHandle.IsValid())
	{
		UMassEntitySettings* Settings = GetMutableDefault<UMassEntitySettings>();
		check(Settings);
		Settings->GetOnInitialized().Remove(OnSettingsInitializedHandle);
	}
}

void UMassEntityEditorSubsystem::Tick(float DeltaTime)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UMassEntityEditorSubsystem::Tick)

	// Local-queue pumping is only safe with the processing queue on; with it off the game-thread processors land
	// on the main queue and a local-only wait would deadlock. The pointer is stable once registered, so it is
	// looked up once while the value below is still read every tick.
	static const IConsoleVariable* UseProcessingQueueCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("mass.UseProcessingQueue"));
	checkf(UseProcessingQueueCVar != nullptr, TEXT("mass.UseProcessingQueue not found. The editor tick relies on it to decide whether "
		"pumping only the local queue is safe."));
	const bool bLocalQueue = UE::Mass::bRunEditorPhasesOnLocalQueue
		&& UseProcessingQueueCVar != nullptr && UseProcessingQueueCVar->GetBool();
	const ENamedThreads::Type PhaseThread = bLocalQueue ? ENamedThreads::GameThread_Local : ENamedThreads::GameThread;

	if (bLocalQueue)
	{
		// The local queue is shared and nothing else pumps it regularly, so pending work would otherwise run
		// between our phases. Clear it before processing starts. The tick owns the game thread from here, though
		// tasks can still arrive on this queue from systems running in the background, or indirectly from work
		// started during the tick itself.
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread_Local);
	}

	IsProcessing = true;

	OnPreTickDelegate.Broadcast(DeltaTime);

	FGraphEventRef CompletionEvent;
	for (int PhaseIndex = 0; PhaseIndex < (int)EMassProcessingPhase::MAX; ++PhaseIndex)
	{
		const FGraphEventArray Prerequisites = { CompletionEvent };
		CompletionEvent = TGraphTask<UE::Mass::FMassEditorPhaseTickTask>::CreateTask(&Prerequisites)
			.ConstructAndDispatchWhenReady(PhaseManager, EMassProcessingPhase(PhaseIndex), DeltaTime, PhaseThread);
	}

	if (CompletionEvent.IsValid())
	{
		if (bLocalQueue)
		{
			// Pump only the game thread's local queue until the phases complete, so foreign AsyncTask(GameThread)
			// work stays on the main queue and is not serviced during the tick. ProcessUntilTasksComplete does not
			// retract named-thread tasks, avoiding the deadlock a local-queue FGraphEvent::Wait would hit.
			FTaskGraphInterface::Get().ProcessUntilTasksComplete({ CompletionEvent }, ENamedThreads::GameThread_Local);
		}
		else
		{
			CompletionEvent->Wait();
		}
	}

	OnPostTickDelegate.Broadcast(DeltaTime);

	IsProcessing = false;
}

void UMassEntityEditorSubsystem::RegisterDynamicProcessor(UMassProcessor& Processor)
{
	checkf(!IsProcessing, TEXT("Unable to add dynamic processors to Mass during processing."));
	PhaseManager->RegisterDynamicProcessor(Processor);
}

void UMassEntityEditorSubsystem::UnregisterDynamicProcessor(UMassProcessor& Processor)
{
	checkf(!IsProcessing, TEXT("Unable to remove dynamic processors to Mass during processing."));
	PhaseManager->UnregisterDynamicProcessor(Processor);
}
