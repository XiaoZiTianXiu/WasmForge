// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module/AnimNextModuleInstance.h"

#include "Variables/UAFInputVariableReference.h"

#if UE_ENABLE_DEBUG_DRAWING
#include "AnimNextDebugDraw.h"
#endif
#include "AnimNextPool.h"
#include "Component/AnimNextComponent.h"
#include "Debug/UAFVariableOverrides.h"
#include "Engine/World.h"
#include "AnimNextStats.h"
#include "Async/TaskGraphInterfaces.h"
#include "SceneInterface.h"
#include "Script/UAFScriptComponent.h"
#include "Algo/TopologicalSort.h"
#include "CrashReporter/CrashReporterHandler.h"
#include "Factory/SystemFactory.h"
#include "Factory/UAFSystemFactoryParams.h"
#include "IClockProvider.h"
#include "Logging/StructuredLog.h"
#include "Misc/EnumerateRange.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Module/ModuleTickFunction.h"
#include "Module/SystemReference.h"
#include "Module/UAFActorTransformComponent.h"
#include "Module/UAFMeshTransformComponent.h"
#include "Module/UAFWeakSystemReference.h"
#include "UObject/UObjectIterator.h"
#include "RewindDebugger/UAFTrace.h"
#include "Script/UAFScriptComponent.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/UAFInputVariableContext.h"
#include "Variables/UAFOutputVariableContext.h"
#include "Variables/UAFOutputVariableReference.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextModuleInstance)

DEFINE_STAT(STAT_AnimNext_InitializeInstance);

FAnimNextModuleInstance::FAnimNextModuleInstance() = default;

FAnimNextModuleInstance::FAnimNextModuleInstance(
		const UUAFSystem* InModule,
		EAnimNextModuleInitMethod InInitMethod)
	: FAnimNextModuleInstance(InModule, nullptr, InInitMethod)
{
}

FAnimNextModuleInstance::FAnimNextModuleInstance(
		const UUAFSystem* InModule,
		UObject* InObject,
		EAnimNextModuleInitMethod InInitMethod)
	: FUAFAssetInstance(StaticStruct())
	, Object(InObject)
	, OutputVariableContext(UE::UAF::FUAFOutputVariableContext::Create())
	, InitState(EInitState::NotInitialized)
	, RunState(ERunState::NotInitialized)
	, InitMethod(InInitMethod)
{
	using namespace UE::UAF;

	ensure(InModule);

	Asset = InModule;

#if UE_ENABLE_DEBUG_DRAWING
	if(Object && Object->GetWorld())
	{
		DebugDraw = MakeUnique<UE::UAF::Debug::FDebugDraw>(Object);
	}
#endif
}

FAnimNextModuleInstance::~FAnimNextModuleInstance()
{
	ResetBindingsAndInstanceData();

#if UE_ENABLE_DEBUG_DRAWING
	DebugDraw.Reset();
#endif

	Object = nullptr;
	Asset = nullptr;
}

void FAnimNextModuleInstance::Initialize(const FUAFSystemFactoryParams& InFactoryParams)
{
	SCOPE_CYCLE_COUNTER(STAT_AnimNext_InitializeInstance);
	
	using namespace UE::UAF;

	check(IsInGameThread());

	const UUAFSystem* System = GetSystem();
	if (System)
	{
#if WITH_EDITOR
		if (System->CompilationState == EAnimNextRigVMAssetState::CompiledWithErrors)
		{
			return;
		}

		for (const UUAFRigVMAsset* StaticallyReferencedAsset : System->ReferencedVariableAssets)
		{
			if (!StaticallyReferencedAsset || StaticallyReferencedAsset->CompilationState == EAnimNextRigVMAssetState::CompiledWithErrors)
			{
				return;
			}
		}
#endif
	}
	else
	{
		return;
	}

	UWorld* World = Object != nullptr ? Object->GetWorld() : nullptr;
	if(World)
	{
		WorldType = World->WorldType;
	}

	// Copy compiled-in components first, as we may have a script component subclass
	CopyDefaultComponents();

	// Get the script events component & all the events that are implemented
	// Note: Calling TryGetComponent here as it will not bind to host automatically.
	//       Binding would involve interaction with variables, which are not handled until after this call
	TConstArrayView<FScriptEventInfo> ImplementedEventInfo;
	if (FUAFScriptComponent* ScriptComponent = TryGetComponent<FUAFScriptComponent>())
	{
		ScriptComponent->Instance = this;
		ImplementedEventInfo = ScriptComponent->GetScriptEvents();
	}

	// Setup tick function graph using module events
	if (ImplementedEventInfo.Num() > 0)
	{
		TransitionToInitState(EInitState::CreatingTasks);

		if (World)
		{
			// Allocate tick functions
			TickFunctions.Reserve(ImplementedEventInfo.Num());
			bool bFoundFirstUserEvent = false;
			FModuleEventTickFunction* PrevTickFunction = nullptr;
			for (int32 EventIndex = 0; EventIndex < ImplementedEventInfo.Num(); EventIndex++)
			{
				const FScriptEventInfo& ModuleEvent = ImplementedEventInfo[EventIndex];
				if (!ModuleEvent.bIsTask)
				{
					continue;
				}

				FModuleEventTickFunction& TickFunction = TickFunctions.AddDefaulted_GetRef();
				TickFunction.bRunOnAnyThread = !ModuleEvent.bIsGameThreadTask;
				TickFunction.ModuleInstance = this;
				TickFunction.Event = ModuleEvent.Event;
				TickFunction.TickGroup = ModuleEvent.TickGroup;
				TickFunction.EndTickGroup = ModuleEvent.EndTickGroup;
				TickFunction.bUserEvent = ModuleEvent.bUserEvent;

				// Perform custom setup
				FTickFunctionBindingContext Context(*this, Object, World);
				if (ModuleEvent.Binding.IsSet())
				{
					ModuleEvent.Binding(Context, TickFunction);
				}

				// Establish linear dependency chain
				if (PrevTickFunction != nullptr)
				{
					TickFunction.AddPrerequisite(Object, *PrevTickFunction);
				}
				PrevTickFunction = &TickFunction;

				// Set up dependencies, if any
				for (const TInstancedStruct<FRigVMTrait_ModuleEventDependency>& DependencyInstance : System->Dependencies)
				{
					const FRigVMTrait_ModuleEventDependency* Dependency = DependencyInstance.GetPtr<FRigVMTrait_ModuleEventDependency>();
					if (Dependency != nullptr && Dependency->EventName == ModuleEvent.Event.GetEventName())
					{
						FModuleDependencyContext ModuleDependencyContext(Object, TickFunction);
						Dependency->OnAddDependency(ModuleDependencyContext);
					}
				}

				if (ModuleEvent.bUserEvent && !ModuleEvent.bIsGameThreadTask)
				{
					// Hook up with Task Sync Manager if possible
					TickFunction.InitializeBatchedWork(World);
				}

				if (ModuleEvent.bUserEvent && !bFoundFirstUserEvent)
				{
					TickFunction.bFirstUserEvent = true;
					bFoundFirstUserEvent = true;

					// Set this first user event to run the initialize event, if it exists
					auto IsInitializeEvent = [](const FScriptEventInfo& InEvent)
					{
						return InEvent.Event.GetEventName() == FRigUnit_AnimNextInitializeEvent::EventName;
					};

					if (const FScriptEventInfo* InitializeEvent = ImplementedEventInfo.FindByPredicate(IsInitializeEvent))
					{
						TickFunction.InitializeEvent = InitializeEvent->Event;
					}

					// Set this first user event to run the bindings event, if it exists
					auto IsExecuteBindingsEvent = [](const FScriptEventInfo& InEvent)
					{
						return InEvent.Event.GetEventName() == FRigUnit_AnimNextExecuteBindings_WT::EventName;
					};

					if (const FScriptEventInfo* BindingsEvent = ImplementedEventInfo.FindByPredicate(IsExecuteBindingsEvent))
					{
						TickFunction.ExecuteBindings_WTEvent = BindingsEvent->Event;
					}
				}
			}

			// Find the last user event - 'end' logic will be called from here
			for (int32 EventIndex = TickFunctions.Num() - 1; EventIndex >= 0; EventIndex--)
			{
				FModuleEventTickFunction& TickFunction = TickFunctions[EventIndex];
				if (TickFunction.bUserEvent)
				{
					TickFunction.bLastUserEvent = true;
					break;
				}
			}
		}

		TransitionToInitState(EInitState::BindingTasks);

		// Register our tick functions
		if(World)
		{
			ULevel* Level = World->PersistentLevel;
			for (FModuleEventTickFunction& TickFunction : TickFunctions)
			{
				TickFunction.RegisterTickFunction(Level);
			}
		}

		TransitionToInitState(EInitState::SetupVariables);

		// TODO: code in EInitState::SetupVariables phase below can probably move to FModuleEventTickFunction::Initialize

		// Initialize variables
#if WITH_EDITOR
		if(bIsRecreatingOnCompile && Variables.bHasBeenInitialized)
		{
			MigrateVariables();
			ReAddVariableSourceComponents();
		}
		else
#endif
		{
			InitializeVariables();
		}

		// Apply factory params to further customize/initialize variables/components
		if (InFactoryParams.IsValid())
		{
			InFactoryParams.InitializeInstance(*this);
		}

		RegisterInputProviders();

		// Ensure components are bound now we can execute user code
		BindDefaultComponents();

		// Worker threads apply host and mesh transforms and must not add components. Add both here.
		(void)GetOrAddComponent<FUAFMeshTransformComponent>();
		(void)GetOrAddComponent<FUAFActorTransformComponent>();
		RepeatLastTransforms();

		TransitionToInitState(EInitState::PendingInitializeEvent);
		TransitionToRunState(ERunState::Running);

		// Just pause now if we arent needing an initial update
		if(InitMethod == EAnimNextModuleInitMethod::None)
		{
			SetEnabled(false);
		}
	}
}

void FAnimNextModuleInstance::RegisterInputProviders()
{
	using namespace UE::UAF;

	check(InputVariableContext.IsValid());

	// On editor recompile re-initialization the overlap keeps surviving entries (and
	// their externally-written values) alive across the swap.
	TArray<TSharedPtr<FUAFInputVariableProviderHandle>> PreviousHandles = MoveTemp(InputProviderHandles);
	InputProviderHandles.Reset();

	auto RegisterProvider = [this](const UObject* InProvider)
	{
		const FInstancedPropertyBag* InputDefaults = FUAFInputVariableContext::GetProviderInputDefaults(InProvider);
		if (InputDefaults != nullptr && InputDefaults->GetNumPropertiesInBag() > 0)
		{
			InputProviderHandles.Add(InputVariableContext->RegisterVariables(InProvider));
		}
	};

	const UUAFSystem* System = GetSystem();
	RegisterProvider(System);
	for (const UUAFRigVMAsset* ReferencedAsset : System->GetReferencedVariableAssets())
	{
		RegisterProvider(ReferencedAsset);
	}
	for (const UScriptStruct* ReferencedStruct : System->GetReferencedVariableStructs())
	{
		RegisterProvider(ReferencedStruct);
	}
}

void FAnimNextModuleInstance::RemoveAllTickDependencies()
{
	using namespace UE::UAF;

	check(IsInGameThread());

	const UUAFSystem* System = GetSystem();
	for (FModuleEventTickFunction& TickFunction : TickFunctions)
	{
		// Dependencies must unregister while the tick function is still alive, otherwise they keep a dangling prerequisite
		if (System != nullptr)
		{
			for (const TInstancedStruct<FRigVMTrait_ModuleEventDependency>& DependencyInstance : System->Dependencies)
			{
				const FRigVMTrait_ModuleEventDependency* Dependency = DependencyInstance.GetPtr<FRigVMTrait_ModuleEventDependency>();
				if (Dependency != nullptr && Dependency->EventName == TickFunction.Event.GetEventName())
				{
					FModuleDependencyContext ModuleDependencyContext(Object, TickFunction);
					Dependency->OnRemoveDependency(ModuleDependencyContext);
				}
			}
		}

		TickFunction.RemoveAllExternalSubsequents();
	}
}

#if UE_ENABLE_DEBUG_DRAWING
void FAnimNextModuleInstance::RemoveDebugDrawPrimitive()
{
	check(IsInGameThread());

	if (DebugDraw)
	{
		DebugDraw->RemovePrimitive();
	}
}
#endif

void FAnimNextModuleInstance::ResetBindingsAndInstanceData()
{
	using namespace UE::UAF;

	check(IsInGameThread());

	TransitionToInitState(EInitState::NotInitialized);
	TransitionToRunState(ERunState::NotInitialized);

#if WITH_EDITOR
	if(!bIsRecreatingOnCompile)
#endif
	{
		for (FModuleEventTickFunction& TickFunction : TickFunctions)
		{
			// We should have released all external dependencies by now via RemoveAllTickDependencies
			check(TickFunction.ExternalSubsequents.Num() == 0);
			TickFunction.UnRegisterTickFunction();
		}

		// Entries survive in the context while any other registrar still holds them.
		InputProviderHandles.Reset();

#if WITH_EDITOR
		DynamicVariableSources.Reset();
#endif
	}

	TickFunctions.Reset();

	ReleaseComponents();
}

void FAnimNextModuleInstance::QueueInputTraitEvent(FAnimNextTraitEventPtr Event)
{
	InputEventList.Push(MoveTemp(Event));
}

void FAnimNextModuleInstance::QueueOutputTraitEvent(FAnimNextTraitEventPtr Event)
{
	OutputEventList.Push(MoveTemp(Event));
}

bool FAnimNextModuleInstance::IsEnabled() const
{
	using namespace UE::UAF;

	check(IsInGameThread());

	return RunState == ERunState::Running;
}

void FAnimNextModuleInstance::SetEnabled(bool bInEnabled)
{
	using namespace UE::UAF;

	check(IsInGameThread());

	// Ensure that we synchronize activation state with actor component if we are hosted there
	if (UActorComponent* Component = Cast<UActorComponent>(Object))
	{
		Component->SetActiveFlag(bInEnabled);
	}

	if(RunState == ERunState::Paused || RunState == ERunState::Running)
	{
		for (FModuleEventTickFunction& TickFunction : TickFunctions)
		{
			TickFunction.SetTickFunctionEnable(bInEnabled);
		}

		TransitionToRunState(bInEnabled ? ERunState::Running : ERunState::Paused);
	}
}

void FAnimNextModuleInstance::UpdateClockDeltaTime(float InTickDeltaTime)
{
	ClockDeltaTime = ClockProvider != nullptr ? ClockProvider->GetClockDeltaTime(InTickDeltaTime) : InTickDeltaTime;
}

void FAnimNextModuleInstance::TransitionToInitState(EInitState InNewState)
{
	switch(InNewState)
	{
	case EInitState::NotInitialized:
		check(InitState == EInitState::NotInitialized || InitState == EInitState::PendingInitializeEvent || InitState == EInitState::SetupVariables || InitState == EInitState::FirstUpdate || InitState == EInitState::Initialized);
		break;
	case EInitState::CreatingTasks:
		check(InitState == EInitState::NotInitialized);
		break;
	case EInitState::BindingTasks:
		check(InitState == EInitState::CreatingTasks);
		break;
	case EInitState::SetupVariables:
		check(InitState == EInitState::BindingTasks);
		break;
	case EInitState::PendingInitializeEvent:
		check(InitState == EInitState::SetupVariables);
		break;
	case EInitState::FirstUpdate:
		check(InitState == EInitState::PendingInitializeEvent);
		break;
	case EInitState::Initialized:
		check(InitState == EInitState::FirstUpdate);
		break;
	default:
		checkNoEntry();
	}

	InitState = InNewState;
}

void FAnimNextModuleInstance::TransitionToRunState(ERunState InNewState)
{
	switch(InNewState)
	{
	case ERunState::Running:
		check(RunState == ERunState::NotInitialized || RunState == ERunState::Paused || RunState == ERunState::Running);
		break;
	case ERunState::Paused:
		check(RunState == ERunState::Paused || RunState == ERunState::Running);
		break;
	case ERunState::NotInitialized:
		check(RunState == ERunState::NotInitialized || RunState == ERunState::Paused || RunState == ERunState::Running);
		break;
	default:
		checkNoEntry();
	}

	RunState = InNewState;
}

void FAnimNextModuleInstance::CopyProxyVariables()
{
	// External writes land in the input variable context; flush them into the live
	// values before evaluation reads
	if (InputVariableContext.IsValid())
	{
		InputVariableContext->FlushDirtyInputs();
	}
}

#if UAF_TRACE_ENABLED
void FAnimNextModuleInstance::Trace()
{
	if (!bTracedThisFrame)
	{
		TRACE_UAF_VARIABLES(this, Object);
		bTracedThisFrame = true;
	}
}
#endif

const UUAFSystem* FAnimNextModuleInstance::GetSystem() const
{
	return CastChecked<UUAFSystem>(Asset, ECastCheckedType::NullAllowed);
}

#if WITH_EDITOR
void FAnimNextModuleInstance::OnCompileJobFinished()
{
	using namespace UE::UAF;
	
	UAF_CRASH_REPORTER_SCOPE(Object, GetSystem(), OnCompileJobFinished);

	FGuardValue_Bitfield(bIsRecreatingOnCompile, true);

	ResetBindingsAndInstanceData();
	Initialize(FUAFSystemFactoryParams());
}

void FAnimNextModuleInstance::ReAddVariableSourceComponents()
{
	if (const UUAFSystem* System = GetSystem())
	{
		System->VisitReferencedVariableSources([this](const UObject* InReferencedVariableSource)
		{
			AddVariableSourceComponents(InReferencedVariableSource);
			return true;
		});
	}

	DynamicVariableSources.Replay([this](const UUAFRigVMAsset* InSource, const TSharedPtr<FUAFInstanceVariableContainer>& InContainer)
	{
		AddVariableSourceComponents(InSource, InContainer);
	});
}

void FAnimNextModuleInstance::FDynamicVariableSources::Record(const UUAFRigVMAsset* InSource, const TSharedPtr<FUAFInstanceVariableContainer>& InContainer)
{
	// Instances come and go between recompiles, so drop the entries whose container has gone to keep the list to live containers
	bool bIsRecorded = false;
	Entries.RemoveAllSwap([InSource, &InContainer, &bIsRecorded](const TPair<TWeakObjectPtr<const UUAFRigVMAsset>, TWeakPtr<FUAFInstanceVariableContainer>>& InEntry)
	{
		if (!InEntry.Key.IsValid() || !InEntry.Value.IsValid())
		{
			return true;
		}
		bIsRecorded |= InEntry.Key == InSource && InEntry.Value.HasSameObject(InContainer.Get());
		return false;
	});
	if (!bIsRecorded)
	{
		Entries.Emplace(InSource, InContainer);
	}
}

void FAnimNextModuleInstance::FDynamicVariableSources::Replay(TFunctionRef<void(const UUAFRigVMAsset*, const TSharedPtr<FUAFInstanceVariableContainer>&)> InFunction)
{
	// InFunction records the live entries again
	TArray<TPair<TWeakObjectPtr<const UUAFRigVMAsset>, TWeakPtr<FUAFInstanceVariableContainer>>> RecordedEntries = MoveTemp(Entries);
	for (const TPair<TWeakObjectPtr<const UUAFRigVMAsset>, TWeakPtr<FUAFInstanceVariableContainer>>& Entry : RecordedEntries)
	{
		const UUAFRigVMAsset* Source = Entry.Key.Get();
		const TSharedPtr<FUAFInstanceVariableContainer> Container = Entry.Value.Pin();
		if (Source && Container)
		{
			InFunction(Source, Container);
		}
	}
}
#endif

#if UE_ENABLE_DEBUG_DRAWING
FRigVMDrawInterface* FAnimNextModuleInstance::GetDebugDrawInterface()
{
	return DebugDraw ? &DebugDraw->DrawInterface : nullptr;
}

void FAnimNextModuleInstance::ShowDebugDrawing(bool bInShowDebugDrawing)
{
	if(DebugDraw)
	{
		DebugDraw->SetEnabled(bInShowDebugDrawing);
	}
}
#endif

void FAnimNextModuleInstance::RunTaskOnGameThread(TUniqueFunction<void(void)>&& InFunction)
{
	UE::UAF::FModuleEventTickFunction::RunTaskOnGameThread(MoveTemp(InFunction));
}

UE::UAF::FModuleEventTickFunction* FAnimNextModuleInstance::FindTickFunctionByName(FName InEventName)
{
	using namespace UE::UAF;

	return const_cast<FModuleEventTickFunction*>(const_cast<const FAnimNextModuleInstance*>(this)->FindTickFunctionByName(InEventName));
}

const UE::UAF::FModuleEventTickFunction* FAnimNextModuleInstance::FindTickFunctionByName(FName InEventName) const
{
	using namespace UE::UAF;

	for(const FModuleEventTickFunction& TickFunction : TickFunctions)
	{
		if (TickFunction.Event.GetEventName() == InEventName)
		{
			return &TickFunction;
		}
	}
	return nullptr;
}

void FAnimNextModuleInstance::BeginExecution(float InDeltaTime)
{
	// Run queued begin tasks first.
	TArray<TUniqueFunction<void(void)>> BeginTasks = MoveTemp(NextBeginAnimTickTasks);
	NextBeginAnimTickTasks.Reset();
	for (TUniqueFunction<void(void)>& BeginTask : BeginTasks)
	{
		BeginTask();
	}

#if UAF_VARIABLE_OVERRIDES_ENABLED
	// Input variable overrides are applied once per tick at the start of update
	if (const UUAFComponent* OverrideHost = Cast<UUAFComponent>(Object))
	{
		OverrideHost->ApplyVariableOverrides(*this, UE::UAF::Debug::EVariableOverrideApplyPhase::InputScope);
	}
#endif

	// Give each component a chance to begin execution
	for(TInstancedStruct<FUAFAssetInstanceComponent>& InstancedStruct : Components)
	{
		FUAFModuleInstanceComponent* Component = InstancedStruct.GetMutablePtr<FUAFModuleInstanceComponent>();
		if (Component == nullptr)
		{
			continue;
		}
		Component->OnBeginExecution(InDeltaTime);
	}
}

void FAnimNextModuleInstance::EndExecution(float InDeltaTime)
{
	// Give the module a chance to handle events
	RaiseTraitEvents(OutputEventList);

	// Give each component a chance to finalize execution
	for(TInstancedStruct<FUAFAssetInstanceComponent>& InstancedStruct : Components)
	{
		FUAFModuleInstanceComponent* Component = InstancedStruct.GetMutablePtr<FUAFModuleInstanceComponent>();
		if (Component == nullptr)
		{
			continue;
		}
		Component->OnEndExecution(InDeltaTime);
	}
}

void FAnimNextModuleInstance::QueueAfterTickGameThreadTasks()
{
	for (TUniqueFunction<void(void)>& AfterTickGameThreadTask : AfterTickGameThreadTasks)
	{
		RunTaskOnGameThread(MoveTemp(AfterTickGameThreadTask));
	}
	AfterTickGameThreadTasks.Reset();
}

void FAnimNextModuleInstance::RaiseTraitEvents(const UE::UAF::FTraitEventList& EventList)
{
	for(TInstancedStruct<FUAFAssetInstanceComponent>& InstancedStruct : Components)
	{
		FUAFModuleInstanceComponent* Component = InstancedStruct.GetMutablePtr<FUAFModuleInstanceComponent>();
		if (Component == nullptr)
		{
			continue;
		}

		// Event handlers can raise events and as such the list may change while we iterate
		// However, if an event is added while we iterate, we will not visit it
		const int32 NumEvents = EventList.Num();
		for (int32 EventIndex = 0; EventIndex < NumEvents; ++EventIndex)
		{
			const FAnimNextTraitEventPtr Event = EventList[EventIndex];
			if (Event->IsValid())
			{
				Component->OnTraitEvent(*Event);
			}
		}
	}
}

EPropertyBagResult FAnimNextModuleInstance::SetInputVariable(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TConstArrayView<uint8> InData)
{
	if (!InputVariableContext.IsValid())
	{
		return EPropertyBagResult::PropertyNotFound;
	}
	return InputVariableContext->SetVariable(InVariable, InType, InData);
}

EPropertyBagResult FAnimNextModuleInstance::WriteInputVariable(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TArrayView<uint8>)> InFunction)
{
	if (!InputVariableContext.IsValid())
	{
		return EPropertyBagResult::PropertyNotFound;
	}
	return InputVariableContext->WriteVariable(InVariable, InType, InFunction);
}

EPropertyBagResult FAnimNextModuleInstance::ReadInputVariable(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TConstArrayView<uint8>)> InFunction)
{
	// Pending writes are visible, so a caller reads back its own write
	if (!InputVariableContext.IsValid())
	{
		return EPropertyBagResult::PropertyNotFound;
	}
	return InputVariableContext->ReadVariable(InVariable, InType, InFunction);
}

EPropertyBagResult FAnimNextModuleInstance::ReadOutputVariable(const FUAFOutputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TConstArrayView<uint8>)> InFunction)
{
	if (!OutputVariableContext.IsValid())
	{
		return EPropertyBagResult::PropertyNotFound;
	}
	return OutputVariableContext->ReadVariable(InVariable, InType, InFunction);
}

EPropertyBagResult FAnimNextModuleInstance::DebugReadInternalVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TConstArrayView<uint8>)> InFunction)
{
	TArrayView<uint8> View;
	const EPropertyBagResult Result = Variables.AccessInternalVariable(InVariable, InType, View);
	if (Result == EPropertyBagResult::Success)
	{
		InFunction(View);
	}
	return Result;
}

EPropertyBagResult FAnimNextModuleInstance::DebugWriteInternalVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TArrayView<uint8>)> InFunction)
{
	TArrayView<uint8> View;
	const EPropertyBagResult Result = Variables.AccessInternalVariable(InVariable, InType, View);
	if (Result == EPropertyBagResult::Success)
	{
		InFunction(View);
	}
	return Result;
}

bool FAnimNextModuleInstance::ReadComponentFromExternal(UScriptStruct* InComponentType, TFunctionRef<void(FConstStructView InComponentStruct)> InFunction)
{
	UE::TReadScopeLock Lock(SystemReferenceLock);

	if (const FUAFAssetInstanceComponent* Component = TryGetComponent(InComponentType))
	{
		InFunction(FConstStructView(InComponentType, (uint8*)Component));
		return true;
	}
	return false;
}

void FAnimNextModuleInstance::SetPendingMeshTransform(const FTransform& InMeshTransform)
{
	PendingMeshTransform.Set(InMeshTransform);
}

void FAnimNextModuleInstance::SetPendingHostTransform(const FTransform& InHostTransform)
{
	PendingHostTransform.Set(InHostTransform);
}

void FAnimNextModuleInstance::RepeatLastTransforms()
{
	PendingMeshTransform.Repeat();
	PendingHostTransform.Repeat();
}

void FAnimNextModuleInstance::ApplyPendingTransforms()
{
	if (const TOptional<FTransform> Mesh = PendingMeshTransform.Consume())
	{
		if (FUAFMeshTransformComponent* MeshTransformComponent = TryGetComponent<FUAFMeshTransformComponent>())
		{
			MeshTransformComponent->SetMeshTransform(*Mesh);
		}
	}
	if (const TOptional<FTransform> Host = PendingHostTransform.Consume())
	{
		if (FUAFActorTransformComponent* ActorTransformComponent = TryGetComponent<FUAFActorTransformComponent>())
		{
			ActorTransformComponent->SetActorTransform(*Host);
		}
	}
}

void FAnimNextModuleInstance::RunScriptEvent(const UE::UAF::FScriptEvent& InEvent, float InDeltaTime)
{
	if (!InEvent.IsCallable())
	{
		return;
	}

	if (FUAFScriptComponent* ScriptComponent = TryGetComponent<FUAFScriptComponent>())
	{
		FAnimNextModuleContextData ContextData(*this, InEvent.GetEventName(), InDeltaTime);
		ScriptComponent->CallEvent(InEvent, ContextData);
	}
}

void FAnimNextModuleInstance::RunScriptEventByName(FName InEventName, float InDeltaTime, const FInstancedPropertyBag* InEventArguments)
{
	UE_MT_SCOPED_WRITE_ACCESS(RigVMAccessDetector);
	if (FUAFScriptComponent* ScriptComponent = TryGetComponent<FUAFScriptComponent>())
	{
		FAnimNextModuleContextData ContextData(*this, InEventName, InDeltaTime);
		ContextData.SetEventArguments(InEventArguments);
		ScriptComponent->CallEventByName(ContextData);
	}
}

void FAnimNextModuleInstance::AddVariableSourceComponents(const UObject* InVariableSource, const TSharedPtr<FUAFInstanceVariableContainer>& InDynamicContainer)
{
	const UUAFRigVMAsset* SourceAsset = Cast<UUAFRigVMAsset>(InVariableSource);
	if (SourceAsset == nullptr || SourceAsset->IsA<UUAFSystem>())
	{
		return;
	}

	// During setup BindDefaultComponents binds every component next, so a source made live then only appends.
	// Later sources become live on the system's own thread, like GetOrAddComponent, so their components bind in place.
	const bool bBindNow = InitState > EInitState::SetupVariables;
	for (const TInstancedStruct<FUAFAssetInstanceComponent>& SourceComponent : SourceAsset->Components)
	{
		if (SourceComponent.GetPtr<FUAFModuleInstanceComponent>() == nullptr)
		{
			continue;
		}

#if WITH_EDITOR
		if (InDynamicContainer.IsValid())
		{
			DynamicVariableSources.Record(SourceAsset, InDynamicContainer);
		}
#endif

		if (TryGetComponent(SourceComponent.GetScriptStruct()) != nullptr)
		{
			continue;
		}

		FUAFAssetInstanceComponent* NewComponentPtr = nullptr;
		{
			// External readers iterate the components under this lock. Binding stays outside it, as OnBindToInstance may add components.
			UE::TWriteScopeLock Lock(SystemReferenceLock);
			NewComponentPtr = &Components.Add_GetRef(SourceComponent).GetMutable<FUAFAssetInstanceComponent>();
		}
		FUAFAssetInstanceComponent& NewComponent = *NewComponentPtr;
		if (bBindNow)
		{
			NewComponent.Instance = this;
			NewComponent.OnBindToInstance();
		}
	}
}

void FAnimNextModuleInstance::RunTaskOnGameThreadAfterTick(TUniqueFunction<void(void)>&& InFunction)
{
	AfterTickGameThreadTasks.Emplace(MoveTemp(InFunction));
}

void FAnimNextModuleInstance::QueueTaskNextBeginAnimTick(TUniqueFunction<void(void)>&& InFunction)
{
	NextBeginAnimTickTasks.Emplace(MoveTemp(InFunction));
}

TArrayView<UE::UAF::FModuleEventTickFunction> FAnimNextModuleInstance::GetTickFunctions()
{
	return TickFunctions;
}

FUAFWeakSystemReference FAnimNextModuleInstance::GetReference() const
{
	FUAFWeakSystemReference Handle;
	Handle.WeakPtr = SharedThis(const_cast<FAnimNextModuleInstance*>(this));
	return Handle;
}

UE::UAF::FModuleEventTickFunction* FAnimNextModuleInstance::FindFirstUserTickFunction()
{
	UE::UAF::FModuleEventTickFunction* FoundTickFunction = TickFunctions.FindByPredicate([](const UE::UAF::FModuleEventTickFunction& InTickFunction)
	{
		return InTickFunction.bFirstUserEvent;
	});

	return FoundTickFunction;
}

UE::UAF::FModuleEventTickFunction* FAnimNextModuleInstance::FindLastUserTickFunction()
{
	const int32 LastUserIndex = TickFunctions.FindLastByPredicate([](const UE::UAF::FModuleEventTickFunction& InTickFunction)
	{
		return InTickFunction.bUserEvent;
	});

	return LastUserIndex != INDEX_NONE ? &TickFunctions[LastUserIndex] : nullptr;
}

void FAnimNextModuleInstance::QueueTask(FName InEventName, UE::UAF::FUniqueSystemTask&& InTaskFunction, UE::UAF::ETaskRunLocation InLocation)
{
	using namespace UE::UAF;

#if UE_AUTORTFM
	// As we only have a SPSC queue under AutoRTFM, we limit enquing tasks to the game thread for now
	check(IsInGameThread());
#endif

	FModuleEventTickFunction* FoundTickFunction = nullptr;
	if(TickFunctions.Num() > 0)
	{
		if(!InEventName.IsNone())
		{
			// Match according to event desc
			FoundTickFunction = TickFunctions.FindByPredicate([InEventName](const FModuleEventTickFunction& InTickFunction)
			{
				return InTickFunction.Event.GetEventName() == InEventName;
			});
		}

		if (FoundTickFunction == nullptr)
		{
			// Fall back to first user function
			FoundTickFunction = TickFunctions.FindByPredicate([](const UE::UAF::FModuleEventTickFunction& InTickFunction)
			{
				return InTickFunction.bFirstUserEvent;
			});
		}
	}

	FModuleEventTickFunction::FTaskQueueType* Queue = nullptr;
	if (FoundTickFunction)
	{
		switch (InLocation)
		{
		case ETaskRunLocation::Before:
			Queue = &FoundTickFunction->PreExecuteTasks;
			break;
		case ETaskRunLocation::After:
			Queue = &FoundTickFunction->PostExecuteTasks;
			break;
		}
	}

	if (Queue)
	{
		Queue->Enqueue(MoveTemp(InTaskFunction));
	}
	else
	{
		UE_LOGFMT(LogAnimation, Warning, "QueueTask: Could not find event '{EventName}' in module '{ModuleName}'", InEventName, GetAssetName());
	}
}
