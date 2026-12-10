// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module/SystemReference.h"

#include "AnimNextDebugDraw.h"
#include "AnimNextPool.h"
#include "AnimNextPoolHandle.h"
#include "AnimNextRigVMAsset.h"
#include "AutoRTFM.h"
#include "UAFDataRegistry.h"
#include "Engine/World.h"
#include "Factory/SystemFactory.h"
#include "Factory/UAFSystemFactoryParams.h"
#include "HAL/IConsoleManager.h"
#include "Logging/StructuredLog.h"
#include "Misc/CoreDelegates.h"
#include "RigVMCore/RigVM.h"
#include "Graph/UAFSystemOutputComponent.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/ModuleTaskContext.h"
#include "Module/ModuleTickFunction.h"
#include "Module/SystemDependency.h"
#include "Module/UAFWeakSystemReference.h"
#include "Containers/MpscQueue.h"
#include "Containers/TransactionallySafeSpscQueue.h"
#include "Module/UAFSystemAssetData.h"
#include "UAF/UAFAssetData.h"

namespace UE::UAF::Private
{
	struct FSystemPool : public FGCObject
	{
		// Global pool of system instances
		TPool<FAnimNextModuleInstance> SystemInstances;

		// Lock for concurrent allocations/resolves
		FTransactionallySafeRWLock SystemInstancesLock;
		
		// Currently dont support a transactionally safe TMpscQueue, so we need to just use Spsc for now for actions that might run in transactions
		// like deletes
		TTransactionallySafeSpscQueue<TUniqueFunction<void()>> PendingDeletes;

		// Actions to perform once world tick is completed each frame
		TMpscQueue<TUniqueFunction<void()>> PendingActions;

		// Deferred cleanup of handles that are released this frame
		void FlushPendingActions()
		{
			using namespace UE::UAF;

			TUniqueFunction<void()> PendingAction;
			while (PendingDeletes.Dequeue(PendingAction))
			{
				PendingAction();
			}

			while (PendingActions.Dequeue(PendingAction))
			{
				PendingAction();
			}
		}

		// FGCObject interface
		virtual void AddReferencedObjects(FReferenceCollector& Collector) override
		{
			UE::TReadScopeLock InstancesLockScope(SystemInstancesLock);

			for (FAnimNextModuleInstance& Instance : SystemInstances)
			{
				Collector.AddPropertyReferencesWithStructARO(FAnimNextModuleInstance::StaticStruct(), &Instance);
			}
		}

		virtual FString GetReferencerName() const override
		{
			return TEXT("UAFSystemPool");
		}
	};

	static FSystemPool* GPool = nullptr;

	static FSystemPool& GetPool()
	{
		checkf(GPool, TEXT("UAF system pool is not initialized"));
		return *GPool;
	}

	// Null when the UAF module hasn't started: its binary can be loaded without it, e.g. by the plugin manager preloading every
	// plugin module's binary from paks, which registers UUAFEngineSubsystem while the module's StartupModule never runs
	static void FlushPendingActionsIfPoolExists()
	{
		if (GPool)
		{
			GPool->FlushPendingActions();
		}
	}

#if !UE_BUILD_SHIPPING
	static bool GValidateInboundTickPrerequisites = false;
	static FAutoConsoleVariableRef CVarValidateInboundTickPrerequisites(
		TEXT("UAF.ValidateInboundTickPrerequisites"),
		GValidateInboundTickPrerequisites,
		TEXT("Diagnostic. When a system instance is released, verify that no other live system still lists one of its tick functions as a tick prerequisite.\n")
		TEXT("Such an edge dangles once the instance is freed, and crashes later in FTickFunction::QueueTickFunction. O(live systems) per release."));
#endif

	static FDelegateHandle GSystemPoolPreExitHandle;

	static void SystemPoolOnPreExit()
	{
		GetPool().FlushPendingActions();

		FCoreDelegates::OnPreExit.Remove(GSystemPoolPreExitHandle);
		GSystemPoolPreExitHandle.Reset();
	}
}

namespace UE::UAF
{

#if !UE_BUILD_SHIPPING
void ValidateNoInboundTickPrerequisites(FAnimNextModuleInstance& InInstance)
{
	check(IsInGameThread());

	if (!Private::GValidateInboundTickPrerequisites)
	{
		return;
	}

	const TArrayView<FModuleEventTickFunction> DyingTickFunctions = InInstance.GetTickFunctions();
	if (DyingTickFunctions.IsEmpty())
	{
		return;
	}

	// Read lock only - we are called before the release is enqueued, so the pool's write lock is not held here.
	UE::TReadScopeLock InstancesLockScope(Private::GetPool().SystemInstancesLock);

	int32 NumDanglingEdges = 0;
	FString FirstOffender;

	for (FAnimNextModuleInstance& OtherInstance : Private::GetPool().SystemInstances)
	{
		if (&OtherInstance == &InInstance)
		{
			continue;
		}

		for (FModuleEventTickFunction& OtherTickFunction : OtherInstance.GetTickFunctions())
		{
			for (const FTickPrerequisite& Prerequisite : OtherTickFunction.GetPrerequisites())
			{
				for (FModuleEventTickFunction& DyingTickFunction : DyingTickFunctions)
				{
					if (Prerequisite.PrerequisiteTickFunction != &DyingTickFunction)
					{
						continue;
					}

					const FString Description = FString::Printf(
						TEXT("'%s' event of system '%s' (object '%s') -> '%s' event of the system being released, '%s' (object '%s')"),
						*OtherTickFunction.Event.GetEventName().ToString(),
						*OtherInstance.GetAssetName().ToString(),
						*GetNameSafe(OtherInstance.GetObject()),
						*DyingTickFunction.Event.GetEventName().ToString(),
						*InInstance.GetAssetName().ToString(),
						*GetNameSafe(InInstance.GetObject()));

					UE_LOGFMT(LogAnimation, Error, "ValidateNoInboundTickPrerequisites: dangling tick prerequisite {Edge}", Description);

					if (NumDanglingEdges++ == 0)
					{
						FirstOffender = Description;
					}
				}
			}
		}
	}

	// One ensure per release regardless of how many edges leaked, so a systemic leak does not drown the log. The
	// individual edges are logged above.
	ensureAlwaysMsgf(NumDanglingEdges == 0,
		TEXT("UAF: releasing a system instance while %d tick prerequisite edge(s) still point at its tick functions. First: %s. ")
		TEXT("This memory is about to be freed, and FTickFunction::Prerequisites only validates the owning UObject - which outlives the ")
		TEXT("instance - so the edge will be dereferenced on a later frame. Whoever added the dependency must remove it before the ")
		TEXT("prerequisite system is destroyed."),
		NumDanglingEdges, *FirstOffender);
}
#endif

struct FCustomSystemDeleter
{
	explicit FCustomSystemDeleter(TPoolHandle<FAnimNextModuleInstance> InHandle)
		: Handle(InHandle)
	{
	}

	void operator()(FAnimNextModuleInstance* InInstance) const
	{
		using namespace UE::UAF;
		check(IsInGameThread());
		if (InInstance)
		{
			check(InInstance == &Private::GetPool().SystemInstances.Get(Handle));
#if UE_ENABLE_DEBUG_DRAWING
			// Unregister any debug-draw primitive synchronously. Releasing the handle only enqueues a deferred pool
			// release below, and the FDebugDraw is not torn down until that runs - but the render scene that owns the
			// primitive may be destroyed first (e.g. on PIE stop). Mirrors FSystemReference::Reset(); idempotent, so a
			// no-op when Reset() already removed it.
			InInstance->RemoveDebugDrawPrimitive();
#endif
			
			// Remove all tick dependencies immediately, as once the handle has been invalidated there is no way for external systems to remove their dependencies
			InInstance->RemoveAllTickDependencies();

#if !UE_BUILD_SHIPPING
			// Anything still pointing at our tick functions after the above is an edge that nothing owns the removal of.
			// Reported here rather than in ResetBindingsAndInstanceData: the destructor runs from the deferred pool flush,
			// under the pool's write lock and with none of the guilty call stack left, whereas this runs synchronously
			// from whatever released the handle.
			ValidateNoInboundTickPrerequisites(*InInstance);
#endif

#if WITH_EDITOR
			InInstance->bHasBeenQueuedForRelease = true;
#endif // WITH_EDITOR

			Private::GetPool().PendingDeletes.Enqueue([Handle = Handle]()
			{
				UE::TWriteScopeLock InstancesLockScope(Private::GetPool().SystemInstancesLock);
				Private::GetPool().SystemInstances.Release(Handle);
			});
		}
	}

	// Handle used for pooled allocation
	TPoolHandle<FAnimNextModuleInstance> Handle;
};

FSystemReference::FSystemReference(FAnimNextModuleInstance& InInstance)
	: Ptr(InInstance.AsShared())
{
}

FSystemReference::FSystemReference(TConstStructView<FUAFSystemFactoryAsset> AssetData, UObject* InObject, EAnimNextModuleInitMethod InitMethod, TSharedPtr<UE::UAF::FUAFInputVariableContext> InInputVariableContext)
{
	check(IsInGameThread() || IsInParallelGameThread());
	{
		LLM_SCOPE_BYNAME(TEXT("UAF"));

		check(AssetData.Get().Validate());

		// The host owns the input variable context; the module never creates it lazily.
		check(InInputVariableContext.IsValid());

		FUAFSystemFactoryParams FactoryParams;
		const UUAFSystem* System = nullptr;

		// Special case for system assets, no need to create a new system
		if (AssetData.GetScriptStruct()->IsChildOf<FUAFSystemFactoryAsset_System>())
		{
			System = AssetData.Get<FUAFSystemFactoryAsset_System>().System.Get();
		}
		else
		{
			FactoryParams = FSystemFactory::GetDefaultParamsForAsset(AssetData);
			System = FSystemFactory::BuildSystem(FactoryParams.GetBuilder());
		}

		if (System == nullptr)
		{
			return;
		}

		FAnimNextModuleInstance* Instance = nullptr;
		TPoolHandle<FAnimNextModuleInstance> Handle;
		{
			UE::TWriteScopeLock InstancesLockScope(Private::GetPool().SystemInstancesLock);
			Handle = Private::GetPool().SystemInstances.Emplace(System, InObject, InitMethod);
			Instance = &Private::GetPool().SystemInstances.Get(Handle);
		}
		Ptr = TSharedPtr<FAnimNextModuleInstance>(Instance, FCustomSystemDeleter(Handle));
		Instance->InputVariableContext = MoveTemp(InInputVariableContext);
		Instance->Initialize(FactoryParams);
	}
}

FSystemReference::FSystemReference(FSystemReference&& InOther)
{
	Ptr = MoveTemp(InOther.Ptr);
}

FSystemReference& FSystemReference::operator=(FSystemReference&& InOther)
{
	Ptr = MoveTemp(InOther.Ptr);
	return *this;
}

void FSystemReference::Init()
{
	checkf(Private::GPool == nullptr, TEXT("UAF: System pool has already been created"));
	Private::GPool = new Private::FSystemPool();

	Private::GSystemPoolPreExitHandle = FCoreDelegates::OnPreExit.AddStatic(&Private::SystemPoolOnPreExit);
}

void FSystemReference::Destroy()
{
	checkf(Private::GPool != nullptr, TEXT("UAF: System pool has already been destroyed"));

	// The pre-exit handler normally runs first and removes itself, but shut down cleanly if we get here before it.
	if (Private::GSystemPoolPreExitHandle.IsValid())
	{
		FCoreDelegates::OnPreExit.Remove(Private::GSystemPoolPreExitHandle);
		Private::GSystemPoolPreExitHandle.Reset();

		Private::GPool->FlushPendingActions();
	}

	checkf(Private::GPool->PendingActions.IsEmpty(), TEXT("UAF: System pool has pending actions that were added after PreExit"));
	checkf(Private::GPool->PendingDeletes.IsEmpty(), TEXT("UAF: System pool has pending deletes that were added after PreExit"));
	checkf(Private::GPool->SystemInstances.Num() == 0, TEXT("UAF: System pool is being destroyed with %d allocated entries"), Private::GPool->SystemInstances.Num());

	delete Private::GPool;
	Private::GPool = nullptr;
}

void FSystemReference::Reset()
{
	check(IsInGameThread());

	if (Ptr)
	{
#if UE_ENABLE_DEBUG_DRAWING
		// Remove debug drawing immediately as the renderer will need to know about this before EOF
		Ptr->RemoveDebugDrawPrimitive();
#endif

		// Remove all tick dependencies immediately, as once the handle has been invalidated there is no way for external systems to remove their dependencies
		Ptr->RemoveAllTickDependencies();
		Ptr.Reset();
	}
}

bool FSystemReference::IsValid() const
{
	return Ptr.IsValid();
}

void FSystemReference::BindOutputToAdapter(UE::UAF::ISystemOutputAdapter& InAdapter) const
{
	check(IsInGameThread());
	if (!IsValid())
	{
		return;
	}

	Ptr->GetOrAddComponent<FUAFSystemOutputComponent>().BindSystemOutputAdapter(InAdapter);
}

void FSystemReference::BindClockToProvider(const UE::UAF::IClockProvider& InProvider) const
{
	check(IsInGameThread());
	if (!IsValid())
	{
		return;
	}

	Ptr->ClockProvider = &InProvider;
}

const UUAFSystem* FSystemReference::GetSystem() const
{
	if (IsValid())
	{
		return Ptr->GetSystem();
	}
	return nullptr;
}

void FSystemReference::SetEnabled(bool bInEnabled) const
{
	using namespace UE::UAF;
	if (IsValid())
	{
		Private::GetPool().PendingActions.Enqueue([WeakPtr = TWeakPtr<FAnimNextModuleInstance>(Ptr), bInEnabled]()
		{
			if (TSharedPtr<FAnimNextModuleInstance> PinnedPtr = WeakPtr.Pin())
			{
				PinnedPtr->SetEnabled(bInEnabled);
			}
		});
	}
}

#if UE_ENABLE_DEBUG_DRAWING
void FSystemReference::ShowDebugDrawing(bool bInShowDebugDrawing) const
{
	using namespace UE::UAF;
	if (IsValid())
	{
		Private::GetPool().PendingActions.Enqueue([WeakPtr = TWeakPtr<FAnimNextModuleInstance>(Ptr), bInShowDebugDrawing]()
		{
			if (TSharedPtr<FAnimNextModuleInstance> PinnedPtr = WeakPtr.Pin())
			{
				PinnedPtr->ShowDebugDrawing(bInShowDebugDrawing);
			}
		});
	}
}
#endif

void FSystemReference::QueueTask(FName InSystemEventName, TUniqueFunction<void(const UE::UAF::FModuleTaskContext&)>&& InTaskFunction, UE::UAF::ETaskRunLocation InLocation) const
{
	using namespace UE::UAF;
	if (IsValid())
	{
		Ptr->QueueTask(InSystemEventName, MoveTemp(InTaskFunction), InLocation);
	}
}

void FSystemReference::QueueInputTraitEvent(FAnimNextTraitEventPtr Event) const
{
	using namespace UE::UAF;
	QueueTask(NAME_None, [Event = MoveTemp(Event)](const FModuleTaskContext& InContext)
	{
		InContext.QueueInputTraitEvent(Event);
	},
	ETaskRunLocation::Before);
}

const FTickFunction* FSystemReference::FindTickFunction(FName InEventName) const
{
	using namespace UE::UAF;
	check(IsInGameThread() || IsInParallelGameThread());
	if (!IsValid())
	{
		UE_LOGFMT(LogAnimation, Warning, "FindTickFunction: Invalid system handle");
		return nullptr;
	}

	const FModuleEventTickFunction* TickFunction = Ptr->FindTickFunctionByName(InEventName);
	if (TickFunction == nullptr)
	{
		UE_LOGFMT(LogAnimation, Warning, "FindTickFunction: Could not find event '{EventName}' in module '{ModuleName}'", InEventName, Ptr->GetAssetName());
		return nullptr;
	}

	if (TickFunction->bUserEvent)
	{
		return TickFunction;
	}

	UE_LOGFMT(LogAnimation, Warning, "FindTickFunction: Event '{EventName}' in module '{ModuleName}' is not a bUserEvent, therefore cannot be exposed", InEventName, Ptr->GetAssetName());
	return nullptr;
}

FName FSystemReference::GetFirstUserEventName() const
{
	check(IsInGameThread());
	if (!IsValid())
	{
		UE_LOGFMT(LogAnimation, Warning, "GetFirstUserEventName: Invalid system handle");
		return FName();
	}

	const FModuleEventTickFunction* TickFunction = Ptr->FindFirstUserTickFunction();
	return TickFunction != nullptr ? TickFunction->Event.GetEventName() : FName();
}

FName FSystemReference::GetLastUserEventName() const
{
	check(IsInGameThread());
	if (!IsValid())
	{
		UE_LOGFMT(LogAnimation, Warning, "GetLastUserEventName: Invalid system handle");
		return FName();
	}

	const FModuleEventTickFunction* TickFunction = Ptr->FindLastUserTickFunction();
	return TickFunction != nullptr ? TickFunction->Event.GetEventName() : FName();
}

void FSystemReference::AddDependency(UObject* InObject, FTickFunction& InTickFunction, FName InEventName, UE::UAF::ESystemDependency InDependency) const
{
	using namespace UE::UAF;
	check(IsInGameThread());
	if (!IsValid())
	{
		UE_LOGFMT(LogAnimation, Warning, "AddDependency: Invalid system handle");
		return;
	}

	FModuleEventTickFunction* TickFunction = Ptr->FindTickFunctionByName(InEventName);
	if (TickFunction == nullptr)
	{
		UE_LOGFMT(LogAnimation, Warning, "AddDependency: Could not find event '{EventName}' in module '{ModuleName}'", InEventName, Ptr->GetAssetName());
		return;
	}

	if (InDependency == ESystemDependency::Prerequisite)
	{
		TickFunction->AddPrerequisite(InObject, InTickFunction);
	}
	else
	{
		TickFunction->AddSubsequent(InObject, InTickFunction);
	}
}

void FSystemReference::RemoveDependency(UObject* InObject, FTickFunction& InTickFunction, FName InEventName, UE::UAF::ESystemDependency InDependency) const
{
	using namespace UE::UAF;
	check(IsInGameThread());
	if (!IsValid())
	{
		UE_LOGFMT(LogAnimation, Warning, "RemoveDependency: Invalid system handle");
		return;
	}

	FModuleEventTickFunction* TickFunction = Ptr->FindTickFunctionByName(InEventName);
	if (TickFunction == nullptr)
	{
		UE_LOGFMT(LogAnimation, Warning, "RemoveDependency: Could not find event '{EventName}' in module '{ModuleName}'", InEventName, Ptr->GetAssetName());
		return;
	}

	if (InDependency == ESystemDependency::Prerequisite)
	{
		TickFunction->RemovePrerequisite(InObject, InTickFunction);
	}
	else
	{
		TickFunction->RemoveSubsequent(InObject, InTickFunction);
	}
}

void FSystemReference::AddSystemEventDependency(FName InSystemEventName, FUAFWeakSystemReference InOtherSystem, FName InOtherSystemEventName, UE::UAF::ESystemDependency InDependency) const
{
	using namespace UE::UAF;
	check(IsInGameThread());
	if (!IsValid())
	{
		UE_LOGFMT(LogAnimation, Warning, "AddDependency: Invalid system handle");
		return;
	}

	TSharedPtr<FAnimNextModuleInstance> OtherInstance = InOtherSystem.WeakPtr.Pin();
	if (!OtherInstance.IsValid())
	{
		UE_LOGFMT(LogAnimation, Warning, "AddDependency: Invalid other system reference");
		return;
	}

	if(Ptr == OtherInstance)
	{
		UE_LOGFMT(LogAnimation, Warning, "AddDependency: Cannot add a dependency on ourselves");
		return;
	}

	FModuleEventTickFunction* TickFunction = OtherInstance->FindTickFunctionByName(InOtherSystemEventName);
	if (TickFunction == nullptr)
	{
		UE_LOGFMT(LogAnimation, Warning, "AddDependency: Could not find event '{EventName}' in module '{ModuleName}'", InOtherSystemEventName, OtherInstance->GetAssetName());
		return;
	}

	AddDependency(OtherInstance->GetObject(), *TickFunction, InSystemEventName, InDependency);
}

void FSystemReference::RemoveSystemEventDependency(FName InSystemEventName, FUAFWeakSystemReference InOtherSystem, FName InOtherSystemEventName, UE::UAF::ESystemDependency InDependency) const
{
	using namespace UE::UAF;
	check(IsInGameThread());
	if (!IsValid())
	{
		return;
	}

	TSharedPtr<FAnimNextModuleInstance> OtherInstance = InOtherSystem.WeakPtr.Pin();
	if (!OtherInstance.IsValid())
	{
		UE_LOGFMT(LogAnimation, Warning, "RemoveDependency: Invalid other system reference");
		return;
	}

	if(Ptr == OtherInstance)
	{
		UE_LOGFMT(LogAnimation, Warning, "RemoveDependency: Cannot remove a dependency on ourselves");
		return;
	}

	FModuleEventTickFunction* TickFunction = OtherInstance->FindTickFunctionByName(InOtherSystemEventName);
	if (TickFunction == nullptr)
	{
		UE_LOGFMT(LogAnimation, Warning, "RemoveDependency: Could not find event '{EventName}' in module '{ModuleName}'", InOtherSystemEventName, OtherInstance->GetAssetName());
		return;
	}

	RemoveDependency(OtherInstance->GetObject(), *TickFunction, InSystemEventName, InDependency);
}

EPropertyBagResult FSystemReference::SetVariable(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TConstArrayView<uint8> InData) const
{
	using namespace UE::UAF;
	if (IsValid())
	{
		return Ptr->SetInputVariable(InVariable, InType, InData);
	}
	return EPropertyBagResult::PropertyNotFound;
}

EPropertyBagResult FSystemReference::WriteVariable(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TArrayView<uint8>)> InFunction) const
{
	using namespace UE::UAF;
	if (IsValid())
	{
		return Ptr->WriteInputVariable(InVariable, InType, InFunction);
	}
	return EPropertyBagResult::PropertyNotFound;
}

EPropertyBagResult FSystemReference::ReadVariable(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TConstArrayView<uint8>)> InFunction) const
{
	if (IsValid())
	{
		return Ptr->ReadInputVariable(InVariable, InType, InFunction);
	}
	return EPropertyBagResult::PropertyNotFound;
}
	
EPropertyBagResult FSystemReference::ReadVariable(
	const FUAFOutputVariableReference& InVariable,
	const FAnimNextParamType& InType,
	TFunctionRef<void(TConstArrayView<uint8>)> InFunction) const
{
	if (IsValid())
	{
		return Ptr->ReadOutputVariable(InVariable, InType, InFunction);
	}
	return EPropertyBagResult::PropertyNotFound;
}

EPropertyBagResult FSystemReference::DebugReadInternalVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TConstArrayView<uint8>)> InFunction) const
{
	if (IsValid())
	{
		return Ptr->DebugReadInternalVariable(InVariable, InType, InFunction);
	}
	return EPropertyBagResult::PropertyNotFound;
}

EPropertyBagResult FSystemReference::DebugWriteInternalVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TArrayView<uint8>)> InFunction) const
{
	if (IsValid())
	{
		return Ptr->DebugWriteInternalVariable(InVariable, InType, InFunction);
	}
	return EPropertyBagResult::PropertyNotFound;
}

void FSystemReference::RunEvent(FName InEventName, float InDeltaTime) const
{
	using namespace UE::UAF;
	check(IsInGameThread() || IsInParallelGameThread());
	if (!IsValid())
	{
		UE_LOGFMT(LogAnimation, Warning, "RunEvent: Invalid system handle");
		return;
	}

	FModuleEventTickFunction* TickFunction = Ptr->FindTickFunctionByName(InEventName);
	if (TickFunction == nullptr)
	{
		UE_LOGFMT(LogAnimation, Warning, "RunEvent: Could not find event '{EventName}' in module '{ModuleName}'", InEventName, Ptr->GetAssetName());
		return;
	}

	TickFunction->Run(InDeltaTime);
}

bool FSystemReference::RunEventByName_ThreadUnsafe(FName InEventName, float InDeltaTime) const
{
	return RunEventByName_Internal(InEventName, InDeltaTime, nullptr);
}

bool FSystemReference::RunEventByName_ThreadUnsafe(FName InEventName, float InDeltaTime, const FInstancedPropertyBag& InArguments) const
{
	return RunEventByName_Internal(InEventName, InDeltaTime, &InArguments);
}

bool FSystemReference::RunEventByName_Internal(FName InEventName, float InDeltaTime, const FInstancedPropertyBag* InArguments) const
{
	using namespace UE::UAF;
	if (!IsValid())
	{
		UE_LOGFMT(LogAnimation, Warning, "RunEventByName_ThreadUnsafe: Invalid system handle");
		return false;
	}

	if (Ptr->InitState < FAnimNextModuleInstance::EInitState::FirstUpdate)
	{
		return false;
	}

	const UUAFSystem* System = Ptr->GetSystem();
	const URigVM* VM = System != nullptr ? System->GetRigVM() : nullptr;
	if (VM == nullptr || !VM->ContainsEntry(InEventName))
	{
		UE_LOGFMT(LogAnimation, Warning, "RunEventByName_ThreadUnsafe: Could not find event '{EventName}' in module '{ModuleName}'", InEventName, Ptr->GetAssetName());
		return false;
	}

	// The caller supplies the clock delta time. The stored clock is left as is so that the frame's events, such as pre and post
	// physics, do not observe a different clock should time scaling change mid tick.
	Ptr->ApplyPendingTransforms();
	Ptr->RunScriptEventByName(InEventName, InDeltaTime, InArguments);
	return true;
}

#if WITH_EDITOR
namespace Private
{
	// Game thread only, like RunInitialTickInEditor.
	static int32 GInitialTickInEditorSuppressCount = 0;
	// Systems whose initial tick was skipped while suppressed; they get it when the last suppression lifts.
	static TArray<TWeakPtr<FAnimNextModuleInstance>> GInitialTicksDeferredInEditor;
}

void FSystemReference::SuppressInitialTickInEditor(bool bInSuppress)
{
	check(IsInGameThread());
	Private::GInitialTickInEditorSuppressCount += bInSuppress ? 1 : -1;
	ensure(Private::GInitialTickInEditorSuppressCount >= 0);
	if (Private::GInitialTickInEditorSuppressCount > 0)
	{
		return;
	}

	// The suppression is over: systems registered meanwhile (the reinstanced copied actors) get the initial tick they skipped, so
	// they show a pose in editor worlds that do not tick.
	TArray<TWeakPtr<FAnimNextModuleInstance>> Deferred = MoveTemp(Private::GInitialTicksDeferredInEditor);
	for (const TWeakPtr<FAnimNextModuleInstance>& WeakInstance : Deferred)
	{
		if (TSharedPtr<FAnimNextModuleInstance> Instance = WeakInstance.Pin())
		{
			if (Instance->GetWorldType() == EWorldType::Editor || Instance->GetWorldType() == EWorldType::EditorPreview)
			{
				FModuleEventTickFunction::InitializeAndRunModule(*Instance);
			}
		}
	}
}

void FSystemReference::RunInitialTickInEditor() const
{
	if (Private::GInitialTickInEditorSuppressCount > 0)
	{
		// Advanced Copy suppresses the tick for the whole copy: a copied actor is reinstanced while its system still calls into the
		// source asset's classes. Remember the system; it is ticked when the copy completes.
		if (IsValid())
		{
			Private::GInitialTicksDeferredInEditor.Add(Ptr);
		}
		return;
	}

	if (IsValid())
	{
		// In editor worlds we run a linearized 'initial tick' to ensure we generate an initial output pose, as these worlds dont always tick
		if( Ptr->GetWorldType() == EWorldType::Editor ||
			Ptr->GetWorldType() == EWorldType::EditorPreview)
		{
			FModuleEventTickFunction::InitializeAndRunModule(*Ptr.Get());
		}
	}
}
#endif // WITH_EDITOR

#if UAF_VARIABLE_OVERRIDES_ENABLED
EPropertyBagResult FSystemReference::DebugGetVariableAnyScope(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TArrayView<uint8> OutValue) const
{
	if (IsValid())
	{
		return Ptr->GetVariable(InVariable, InType, OutValue);
	}
	return EPropertyBagResult::PropertyNotFound;
}
#endif // UAF_VARIABLE_OVERRIDES_ENABLED

bool FSystemReference::ReadComponent(UScriptStruct* InComponentType, TFunctionRef<void(FConstStructView InComponentStruct)> InFunction) const
{
	if (IsValid())
	{
		return Ptr->ReadComponentFromExternal(InComponentType, InFunction);
	}
	return false;
}

void FSystemReference::SetMeshTransform(const FTransform& InMeshTransform) const
{
	if (IsValid())
	{
		// Store on commit so a transaction never holds the pending value's lock
		const TSharedPtr<FAnimNextModuleInstance> Instance = Ptr;
		UE_AUTORTFM_ONCOMMIT(Instance, InMeshTransform)
		{
			Instance->SetPendingMeshTransform(InMeshTransform);
		};
	}
}

void FSystemReference::SetHostTransform(const FTransform& InHostTransform) const
{
	if (IsValid())
	{
		// Store on commit so a transaction never holds the pending value's lock
		const TSharedPtr<FAnimNextModuleInstance> Instance = Ptr;
		UE_AUTORTFM_ONCOMMIT(Instance, InHostTransform)
		{
			Instance->SetPendingHostTransform(InHostTransform);
		};
	}
}

} //end namespace UE::UAF

UUAFEngineSubsystem::UUAFEngineSubsystem()
{
	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
#if WITH_EDITOR
		OnCompileJobFinishedHandle = UUAFRigVMAsset::OnCompileJobFinished().AddUObject(this, &UUAFEngineSubsystem::OnCompileJobFinished);

		// The engine starts a frame before any world ticks, so no other thread reads the reference poses.
		// A world tick callback is not safe for the update, because a world can tick inside the tick of another world.
		// For example, a UMG viewport widget ticks its preview world while the systems of the outer world can still read the poses.
		OnBeginFrameHandle = FCoreDelegates::OnBeginFrame.AddLambda([]()
		{
			UE::UAF::FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();
		});
#endif

		OnPreGarbageCollectHandle = FCoreUObjectDelegates::GetPreGarbageCollectDelegate().AddLambda([]()
		{
			// Ensure we flush any pending releases before we perform GC, as we could
			// end up with spurious references to already-released systems
			UE::UAF::Private::FlushPendingActionsIfPoolExists();
		});

		OnWorldPreActorTickHandle = FWorldDelegates::OnWorldPreActorTick.AddLambda([this](UWorld* InWorld, ELevelTick InTickType, float InDeltaSeconds)
		{
			if (InTickType == LEVELTICK_All || InTickType == LEVELTICK_ViewportsOnly)
			{
				UE::UAF::Private::FlushPendingActionsIfPoolExists();
			}
		});
	}
}

void UUAFEngineSubsystem::BeginDestroy()
{
	Super::BeginDestroy();

	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
#if WITH_EDITOR
		UUAFRigVMAsset::OnCompileJobFinished().Remove(OnCompileJobFinishedHandle);
		FCoreDelegates::OnBeginFrame.Remove(OnBeginFrameHandle);
#endif

		FCoreUObjectDelegates::GetPreGarbageCollectDelegate().Remove(OnPreGarbageCollectHandle);
		FWorldDelegates::OnWorldPreActorTick.Remove(OnWorldPreActorTickHandle);
	}
}

#if WITH_EDITOR
void UUAFEngineSubsystem::OnCompileJobFinished(UUAFRigVMAsset* InAsset)
{
	using namespace UE::UAF;

	// Flush any pending (queued up) instance release/destroy actions 
	Private::GetPool().FlushPendingActions();

	check(IsInGameThread());
	UE::TReadScopeLock InstancesLockScope(Private::GetPool().SystemInstancesLock);

	for (FAnimNextModuleInstance& Instance : Private::GetPool().SystemInstances)
	{
		if (Instance.GetSystem() == InAsset && ensure(Instance.bHasBeenQueuedForRelease == false))
		{
			Instance.OnCompileJobFinished();
		}
	}
}
#endif
