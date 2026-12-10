// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovementModifierLogic.h"
#include "Blueprint/BlueprintExceptionInfo.h"
#include "MoveLibrary/MovementUtilsTypes.h"
#include "MoveProposer.h"
#include "MoverLog.h"
#include "MoverSimulationTypes.h"
#include "MoverWildcardThunkUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovementModifierLogic)

FMovementModifierInstancedData::FMovementModifierInstancedData()
{
}

UScriptStruct* FMovementModifierInstancedData::GetScriptStruct() const
{
	return FMovementModifierInstancedData::StaticStruct();
}

bool FMovementModifierInstancedData::operator==(const FMovementModifierInstancedData& Other) const
{
	return GetScriptStruct() == Other.GetScriptStruct()
		&& StartSimTimeMs == Other.StartSimTimeMs
		&& DurationMs == Other.DurationMs;
}

void FMovementModifierInstancedData::NetSerialize(FArchive& Ar)
{
	Ar << StartSimTimeMs;
	Ar << DurationMs;
}

TSharedPtr<FMovementModifierInstancedData> FMovementModifierInstancedData::MakeDefaultInstance(const UScriptStruct* DataType)
{
	// Only reflected subtypes of this struct are safe to construct here: the size and initializer come from
	// CppStructOps, so an unrelated type would produce memory the rest of the system would reinterpret.
	if (!DataType || !DataType->IsChildOf(FMovementModifierInstancedData::StaticStruct()) || !DataType->GetCppStructOps())
	{
		return nullptr;
	}

	FMovementModifierInstancedData* NewData = static_cast<FMovementModifierInstancedData*>(FMemory::Malloc(DataType->GetCppStructOps()->GetSize()));
	DataType->InitializeStruct(NewData);

	// The struct was placement-constructed into raw memory, so it has to be destroyed through reflection too.
	return TSharedPtr<FMovementModifierInstancedData>(NewData, [DataType](FMovementModifierInstancedData* Value)
		{
			DataType->DestroyStruct(Value);
			FMemory::Free(Value);
		});
}

UMovementModifierLogic::UMovementModifierLogic()
	: InstancedDataStructType(FMovementModifierInstancedData::StaticStruct())
{
}

bool UMovementModifierLogic::IsFinished(const FMoverTimeStep& TimeStep) const
{
	if (!CurrentInstancedData.IsValid() || CurrentInstancedData->DurationMs < 0.0)
	{
		return false;
	}

	return CurrentInstancedData->StartSimTimeMs >= 0.0
		&& CurrentInstancedData->StartSimTimeMs + CurrentInstancedData->DurationMs <= TimeStep.BaseSimTimeMs;
}

UWorld* UMovementModifierLogic::GetWorld() const
{
	// Blueprint editors call GetWorld() on the class default object to decide whether world context nodes (traces, timers,
	// Print String) can be used in a logic graph. Overriding it, and returning null for templates, is what enables them.
	if (IsTemplate())
	{
		return nullptr;
	}

	const UObject* Outer = GetOuter();
	return Outer ? Outer->GetWorld() : nullptr;
}

bool UMovementModifierLogic::HasGameplayTag(const FMovementModifierInstancedData& InstanceData, FGameplayTag TagToFind, bool bExactMatch) const
{
	FGameplayTagContainer Tags;
	GetGameplayTags(InstanceData, Tags);
	return bExactMatch ? Tags.HasTagExact(TagToFind) : Tags.HasTag(TagToFind);
}

#define LOCTEXT_NAMESPACE "MovementModifierLogic"

void UMovementModifierLogic::PostInitProperties()
{
	Super::PostInitProperties();

	// Event overrides live on a Blueprint's generated class. Native classes have none, so they skip the lookups.
	const UClass* Class = GetClass();
	if (Class->IsNative())
	{
		return;
	}

	const auto AddIfImplementedInScript = [this, Class](FName EventName, EMovementModifierScriptEvents Event)
	{
		if (Class->IsFunctionImplementedInScript(EventName))
		{
			ScriptDispatchedEvents |= Event;
		}
	};

	AddIfImplementedInScript(GET_FUNCTION_NAME_CHECKED(UMovementModifierLogic, K2_OnActivated), EMovementModifierScriptEvents::OnActivated);
	AddIfImplementedInScript(GET_FUNCTION_NAME_CHECKED(UMovementModifierLogic, K2_OnDeactivated), EMovementModifierScriptEvents::OnDeactivated);
	AddIfImplementedInScript(GET_FUNCTION_NAME_CHECKED(UMovementModifierLogic, K2_OnPreMovement), EMovementModifierScriptEvents::OnPreMovement);
	AddIfImplementedInScript(GET_FUNCTION_NAME_CHECKED(UMovementModifierLogic, K2_OnPostMovement), EMovementModifierScriptEvents::OnPostMovement);
	AddIfImplementedInScript(GET_FUNCTION_NAME_CHECKED(UMovementModifierLogic, K2_IsFinished), EMovementModifierScriptEvents::IsFinished);
	AddIfImplementedInScript(GET_FUNCTION_NAME_CHECKED(UMovementModifierLogic, K2_GenerateMove), EMovementModifierScriptEvents::GenerateMove);
}

void UMovementModifierLogic::DispatchOnActivated(const FInstancedMovementModifierActivatedParams& Params)
{
	if (EnumHasAnyFlags(ScriptDispatchedEvents, EMovementModifierScriptEvents::OnActivated))
	{
		TGuardValue<const FInstancedMovementModifierActivatedParams*> ParamsGuard(DispatchingActivatedParams, &Params);
		const FMoverModifierStepContext StepContext{ Params.StartingState.InputCmd, Params.SyncState, Params.AuxState };
		const FMoverSimulationStepScope StepScope(StepContext);
		K2_OnActivated(Params.TimeStep, StepScope.GetHandle(), Params.Reason);
	}
	else
	{
		OnActivated(Params);
	}
}

void UMovementModifierLogic::DispatchOnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	if (EnumHasAnyFlags(ScriptDispatchedEvents, EMovementModifierScriptEvents::OnDeactivated))
	{
		TGuardValue<const FInstancedMovementModifierDeactivatedParams*> ParamsGuard(DispatchingDeactivatedParams, &Params);
		const FMoverModifierStepContext StepContext{ Params.StartingState.InputCmd, Params.SyncState, Params.AuxState };
		const FMoverSimulationStepScope StepScope(StepContext);
		K2_OnDeactivated(Params.TimeStep, StepScope.GetHandle(), Params.Reason);
	}
	else
	{
		OnDeactivated(Params);
	}
}

void UMovementModifierLogic::DispatchOnPreMovement(const FInstancedMovementModifierPreMovementParams& Params)
{
	if (EnumHasAnyFlags(ScriptDispatchedEvents, EMovementModifierScriptEvents::OnPreMovement))
	{
		TGuardValue<const FInstancedMovementModifierPreMovementParams*> ParamsGuard(DispatchingPreMovementParams, &Params);
		const FMoverModifierStepContext StepContext{ Params.StartingState.InputCmd, Params.SyncState, Params.AuxState };
		const FMoverSimulationStepScope StepScope(StepContext);
		K2_OnPreMovement(Params.TimeStep, StepScope.GetHandle());
	}
	else
	{
		OnPreMovement(Params);
	}
}

void UMovementModifierLogic::DispatchOnPostMovement(const FInstancedMovementModifierPostMovementParams& Params)
{
	if (EnumHasAnyFlags(ScriptDispatchedEvents, EMovementModifierScriptEvents::OnPostMovement))
	{
		TGuardValue<const FInstancedMovementModifierPostMovementParams*> ParamsGuard(DispatchingPostMovementParams, &Params);
		// The only event whose native callback can change the state, so the only one given somewhere to write.
		const FMoverModifierStepContext StepContext{ Params.StartingState.InputCmd, Params.OutSyncState, Params.OutAuxState, &Params.OutSyncState, &Params.OutAuxState };
		const FMoverSimulationStepScope StepScope(StepContext);
		K2_OnPostMovement(Params.TimeStep, StepScope.GetHandle());
	}
	else
	{
		OnPostMovement(Params);
	}
}

bool UMovementModifierLogic::DispatchIsFinished(const FMoverTimeStep& TimeStep) const
{
	if (EnumHasAnyFlags(ScriptDispatchedEvents, EMovementModifierScriptEvents::IsFinished))
	{
		return K2_IsFinished(TimeStep);
	}

	return IsFinished(TimeStep);
}

bool UMovementModifierLogic::DispatchGenerateMove(const IMoveProposer& MoveProposer, const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	if (EnumHasAnyFlags(ScriptDispatchedEvents, EMovementModifierScriptEvents::GenerateMove))
	{
		TGuardValue<const FInstancedMovementModifierGenerateMoveParams*> ParamsGuard(DispatchingGenerateMoveParams, &Params);
		const FMoverModifierStepContext StepContext{ Params.StartingState.InputCmd, Params.StartingState.SyncState, Params.StartingState.AuxState };
		const FMoverSimulationStepScope StepScope(StepContext);
		return K2_GenerateMove(Params.TimeStep, StepScope.GetHandle(), OutProposedMove);
	}

	return MoveProposer.GenerateMove(Params, OutProposedMove);
}

void UMovementModifierLogic::K2_OnActivated_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, EMovementModifierActivationReason Reason)
{
	if (ensureMsgf(DispatchingActivatedParams, TEXT("%s: On Activated's parent call ran outside a dispatch."), *GetName()))
	{
		OnActivated(*DispatchingActivatedParams);
	}
}

void UMovementModifierLogic::K2_OnDeactivated_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, EMovementModifierDeactivationReason Reason)
{
	if (ensureMsgf(DispatchingDeactivatedParams, TEXT("%s: On Deactivated's parent call ran outside a dispatch."), *GetName()))
	{
		OnDeactivated(*DispatchingDeactivatedParams);
	}
}

void UMovementModifierLogic::K2_OnPreMovement_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle)
{
	if (ensureMsgf(DispatchingPreMovementParams, TEXT("%s: On Pre Movement's parent call ran outside a dispatch."), *GetName()))
	{
		OnPreMovement(*DispatchingPreMovementParams);
	}
}

void UMovementModifierLogic::K2_OnPostMovement_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle)
{
	if (ensureMsgf(DispatchingPostMovementParams, TEXT("%s: On Post Movement's parent call ran outside a dispatch."), *GetName()))
	{
		OnPostMovement(*DispatchingPostMovementParams);
	}
}

bool UMovementModifierLogic::K2_IsFinished_Implementation(const FMoverTimeStep& TimeStep) const
{
	return IsFinished(TimeStep);
}

bool UMovementModifierLogic::K2_GenerateMove_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, FProposedMove& OutProposedMove) const
{
	const IMoveProposer* MoveProposer = Cast<IMoveProposer>(this);
	if (!MoveProposer || !ensureMsgf(DispatchingGenerateMoveParams, TEXT("%s: Generate Move's parent call ran outside a dispatch."), *GetName()))
	{
		return false;
	}

	return MoveProposer->GenerateMove(*DispatchingGenerateMoveParams, OutProposedMove);
}

bool UMovementModifierLogic::CanAccessActiveModifierDataAs(const UScriptStruct* DataType, FText& OutError) const
{
	const FMovementModifierInstancedData* ActiveData = TryAccessExecutionData();
	if (!ActiveData)
	{
		OutError = LOCTEXT("NoActiveModifier", "Active modifier data is only available inside the modifier logic's events.");
		return false;
	}

	// Copying through DataType touches only the part of the active data that DataType describes, which is safe when DataType is the
	// active data's type or a parent of it.
	const UScriptStruct* ActiveDataType = ActiveData->GetScriptStruct();
	if (!DataType || !ActiveDataType || !ActiveDataType->IsChildOf(DataType))
	{
		OutError = FText::Format(LOCTEXT("MismatchedModifierDataType", "Active modifier data is of type {0}, which can't be accessed as {1}."),
			FText::FromString(GetNameSafe(ActiveDataType)),
			FText::FromString(GetNameSafe(DataType)));
		return false;
	}

	return true;
}

bool UMovementModifierLogic::ReadActiveModifierData(const UScriptStruct* DataType, void* OutData) const
{
	FText Error;
	if (!OutData || !CanAccessActiveModifierDataAs(DataType, Error))
	{
		return false;
	}

	DataType->CopyScriptStruct(OutData, TryAccessExecutionData());
	return true;
}

bool UMovementModifierLogic::WriteActiveModifierData(const UScriptStruct* DataType, const void* InData) const
{
	FText Error;
	if (!InData || !CanAccessActiveModifierDataAs(DataType, Error))
	{
		return false;
	}

	// The start time is stamped by the simulation and identifies the activation across the network, so a copy made before the
	// activation started (or from a fresh struct) mustn't overwrite it.
	FMovementModifierInstancedData* ActiveData = TryAccessExecutionData();
	const double StartSimTimeMs = ActiveData->StartSimTimeMs;
	DataType->CopyScriptStruct(ActiveData, InData);
	ActiveData->StartSimTimeMs = StartSimTimeMs;
	return true;
}

bool UMovementModifierLogic::K2_GetActiveModifierData(int32& OutData) const
{
	// Never called: the custom thunk below runs instead.
	checkNoEntry();
	return false;
}

DEFINE_FUNCTION(UMovementModifierLogic::execK2_GetActiveModifierData)
{
	UE::Mover::Private::StepWildcardParameter(Stack);

	const FStructProperty* DataProperty = CastField<FStructProperty>(Stack.MostRecentProperty);
	uint8* OutDataPtr = Stack.MostRecentPropertyAddress;

	P_FINISH;

	const UScriptStruct* DataType = DataProperty ? DataProperty->Struct.Get() : nullptr;
	FText Error;
	if (!OutDataPtr || !P_THIS->CanAccessActiveModifierDataAs(DataType, Error))
	{
		const FBlueprintExceptionInfo ExceptionInfo(EBlueprintExceptionType::AbortExecution,
			FText::Format(LOCTEXT("GetActiveModifierDataFailed", "Get Active Modifier Data: {0}"), Error));
		FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
		*static_cast<bool*>(RESULT_PARAM) = false;
		return;
	}

	P_NATIVE_BEGIN;
	*static_cast<bool*>(RESULT_PARAM) = P_THIS->ReadActiveModifierData(DataType, OutDataPtr);
	P_NATIVE_END;
}

bool UMovementModifierLogic::K2_SetActiveModifierData(const int32& InData) const
{
	// Never called: the custom thunk below runs instead.
	checkNoEntry();
	return false;
}

DEFINE_FUNCTION(UMovementModifierLogic::execK2_SetActiveModifierData)
{
	UE::Mover::Private::StepWildcardParameter(Stack);

	const FStructProperty* DataProperty = CastField<FStructProperty>(Stack.MostRecentProperty);
	const uint8* InDataPtr = Stack.MostRecentPropertyAddress;

	P_FINISH;

	const UScriptStruct* DataType = DataProperty ? DataProperty->Struct.Get() : nullptr;
	FText Error;
	if (!InDataPtr || !P_THIS->CanAccessActiveModifierDataAs(DataType, Error))
	{
		const FBlueprintExceptionInfo ExceptionInfo(EBlueprintExceptionType::AbortExecution,
			FText::Format(LOCTEXT("SetActiveModifierDataFailed", "Set Active Modifier Data: {0}"), Error));
		FBlueprintCoreDelegates::ThrowScriptException(P_THIS, Stack, ExceptionInfo);
		*static_cast<bool*>(RESULT_PARAM) = false;
		return;
	}

	P_NATIVE_BEGIN;
	*static_cast<bool*>(RESULT_PARAM) = P_THIS->WriteActiveModifierData(DataType, InDataPtr);
	P_NATIVE_END;
}

#undef LOCTEXT_NAMESPACE

class FScopedMovementModifierLogicContext
{
public:
	FScopedMovementModifierLogicContext(UMovementModifierLogic& InLogic, const TSharedPtr<FMovementModifierInstancedData>& InData)
		: Logic(InLogic)
	{
		Logic.CurrentInstancedData = InData;
	}

	~FScopedMovementModifierLogicContext()
	{
		Logic.CurrentInstancedData.Reset();
	}

private:
	UMovementModifierLogic& Logic;
};

FMovementModifierInstance::FMovementModifierInstance()
	: Logic(nullptr)
	, LogicClass(nullptr)
{
}

FMovementModifierInstance::FMovementModifierInstance(const TSharedRef<FMovementModifierInstancedData>& InData, UMovementModifierLogic* InLogic)
	: Data(InData)
	, Logic(InLogic)
	// Recorded so the instance can still be identified and re-bound if GC clears Logic.
	, LogicClass(InLogic ? InLogic->GetClass() : nullptr)
{
	if (Logic)
	{
		ensureMsgf(HasValidLogicAndData(), TEXT("Instanced movement modifier logic and data types do not match."));
	}
}

FMovementModifierInstance::FMovementModifierInstance(const TSharedRef<FMovementModifierInstancedData>& InData, TSubclassOf<UMovementModifierLogic> InLogicClass)
	: Data(InData)
	, Logic(nullptr)
	, LogicClass(InLogicClass)
{
}

bool FMovementModifierInstance::HasGameplayTag(FGameplayTag TagToFind, bool bExactMatch) const
{
	return HasValidLogicAndData() && Logic->HasGameplayTag(*Data, TagToFind, bExactMatch);
}

void FMovementModifierInstance::GetGameplayTags(FGameplayTagContainer& InOutTags) const
{
	if (HasValidLogicAndData())
	{
		Logic->GetGameplayTags(*Data, InOutTags);
	}
}

bool FMovementModifierInstance::ResolveMissingLogicObjects(const TArray<TObjectPtr<UMovementModifierLogic>>& RegisteredLogic)
{
	if (HasLogicObject())
	{
		return true;
	}

	if (!LogicClass)
	{
		return false;
	}

	for (const TObjectPtr<UMovementModifierLogic>& RegisteredEntry : RegisteredLogic)
	{
		// Entries can be null: GC clears references to logic that has been marked as garbage. Read each once.
		UMovementModifierLogic* Candidate = RegisteredEntry.Get();
		if (!Candidate || Candidate->GetClass() != LogicClass)
		{
			continue;
		}

		// The logic class and the data type arrive independently (e.g. over the network), so check they're compatible.
		const UScriptStruct* DataType = Data.IsValid() ? Data->GetScriptStruct() : nullptr;
		if (!Candidate->IsCompatibleDataType(DataType))
		{
			UE_LOGF(LogMover, Warning, "Instanced movement modifier with logic class %ls has data of type %ls, which isn't compatible with the logic's data type %ls. The logic won't be bound.",
				*LogicClass->GetName(),
				*GetNameSafe(DataType),
				*GetNameSafe(Candidate->GetInstancedDataType()));

			return false;
		}

		Logic = Candidate;
		return true;
	}

	UE_LOGF(LogMover, Warning, "Instanced movement modifier logic %ls is not registered. The modifier can't run.", *LogicClass->GetName());
	return false;
}

bool FMovementModifierInstance::HasValidLogicAndData() const
{
	if (!Data.IsValid() || Logic == nullptr)
	{
		return false;
	}

	return Logic->IsCompatibleDataType(Data->GetScriptStruct());
}

void FMovementModifierInstance::OnActivated(const FInstancedMovementModifierActivatedParams& Params) const
{
	if (ensure(HasValidLogicAndData()))
	{
		// Stamped before the callback, so it can read the activation's start time. An activation restored from the authority
		// (replication or rollback) carries the authority's start time; keep it.
		if (Data->StartSimTimeMs < 0.0)
		{
			Data->StartSimTimeMs = Params.TimeStep.BaseSimTimeMs;
		}

		FScopedMovementModifierLogicContext Context(*Logic, Data);
		Logic->DispatchOnActivated(Params);
	}
}

void FMovementModifierInstance::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params) const
{
	if (ensure(HasValidLogicAndData()))
	{
		FScopedMovementModifierLogicContext Context(*Logic, Data);
		Logic->DispatchOnDeactivated(Params);
	}
}

void FMovementModifierInstance::OnPreMovement(const FInstancedMovementModifierPreMovementParams& Params) const
{
	if (ensure(HasValidLogicAndData()))
	{
		FScopedMovementModifierLogicContext Context(*Logic, Data);
		Logic->DispatchOnPreMovement(Params);
	}
}

void FMovementModifierInstance::OnPostMovement(const FInstancedMovementModifierPostMovementParams& Params) const
{
	if (ensure(HasValidLogicAndData()))
	{
		FScopedMovementModifierLogicContext Context(*Logic, Data);
		Logic->DispatchOnPostMovement(Params);
	}
}

bool FMovementModifierInstance::IsFinished(const FMoverTimeStep& TimeStep) const
{
	if (!ensure(HasValidLogicAndData()))
	{
		return true;
	}

	FScopedMovementModifierLogicContext Context(*Logic, Data);
	return Logic->DispatchIsFinished(TimeStep);
}

bool FMovementModifierInstance::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove, uint8& OutPriority) const
{
	const IMoveProposer* MoveProposer = Cast<IMoveProposer>(Logic);
	if (!MoveProposer || !ensure(HasValidLogicAndData()))
	{
		return false;
	}

	FScopedMovementModifierLogicContext Context(*Logic, Data);
	if (!Logic->DispatchGenerateMove(*MoveProposer, Params, OutProposedMove))
	{
		return false;
	}

	// As with layered moves, a preferred mode is only proposed on the activation's first substep. Proposed every substep, it would
	// pull the simulation back into that mode after any transition out of it.
	if (Data->StartSimTimeMs < Params.TimeStep.BaseSimTimeMs)
	{
		OutProposedMove.PreferredMode = NAME_None;
	}

	OutPriority = MoveProposer->GetMovePriority();
	return true;
}

FMovementModifierInstance FMovementModifierInstance::Clone() const
{
	if (!Data.IsValid())
	{
		return FMovementModifierInstance();
	}

	FMovementModifierInstance Cloned(TSharedRef<FMovementModifierInstancedData>(Data->Clone()), Logic.Get());
	Cloned.LogicClass = LogicClass;
	Cloned.SetHandle(Handle);
	return Cloned;
}

void FMovementModifierInstance::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(Logic);
	Collector.AddReferencedObject(LogicClass);

	// Null for a default-constructed instance.
	if (Data.IsValid())
	{
		Data->AddReferencedObjects(Collector);
	}
}

bool FMovementModifierInstance::operator==(const FMovementModifierInstance& Other) const
{
	return GetLogicClass() == Other.GetLogicClass()
		&& Data.IsValid() == Other.Data.IsValid()
		&& (!Data.IsValid() || *Data == *Other.Data);
}

void FMovementModifierInstance::NetSerialize(FArchive& Ar)
{
	TCheckedObjPtr<UScriptStruct> DataStructType = Data.IsValid() ? Data->GetScriptStruct() : nullptr;
	UScriptStruct* ExistingDataType = DataStructType.Get();
	Ar << DataStructType;

	// Serialized as a plain object reference, which can name any object. Cast checks it's a class before anything below
	// treats it as one. (TCheckedObjPtr can't do this for UClass, which hides IsA.)
	UObject* SerializedLogicClass = const_cast<UClass*>(GetLogicClass());
	Ar << SerializedLogicClass;

	if (Ar.IsLoading())
	{
		UClass* LoadedClass = Cast<UClass>(SerializedLogicClass);
		if (SerializedLogicClass && !LoadedClass)
		{
			UE_LOGF(LogMover, Error, "FMovementModifierInstance::NetSerialize: Serialized modifier logic class is not a class.");
			Ar.SetError();
			return;
		}

		// Keep only modifier logic classes, so GetLogicClass never reports anything else; without one, binding fails
		// and the modifier is dropped.
		const bool bIsLogicClass = LoadedClass && LoadedClass->IsChildOf(UMovementModifierLogic::StaticClass());
		UClass* NewLogicClass = bIsLogicClass ? LoadedClass : nullptr;

		// A bound logic object of another class is stale; the simulation re-binds from the class.
		if (Logic && Logic->GetClass() != NewLogicClass)
		{
			Logic = nullptr;
		}
		LogicClass = NewLogicClass;
	}

	if (!DataStructType.IsValid() || !DataStructType->IsChildOf(FMovementModifierInstancedData::StaticStruct()))
	{
		Ar.SetError();
		return;
	}

	if (Ar.IsLoading() && (ExistingDataType != DataStructType.Get() || !Data.IsValid()))
	{
		Data = FMovementModifierInstancedData::MakeDefaultInstance(DataStructType.Get());
		if (!Data.IsValid())
		{
			Ar.SetError();
			return;
		}

		// The logic was bound against the old data type.
		Logic = nullptr;
	}

	Data->NetSerialize(Ar);
}

FMovementModifierInstanceGroup::FMovementModifierInstanceGroup() = default;

FMovementModifierInstanceGroup::FMovementModifierInstanceGroup(const FMovementModifierInstanceGroup& Other)
{
	*this = Other;
}

FMovementModifierInstanceGroup& FMovementModifierInstanceGroup::operator=(const FMovementModifierInstanceGroup& Other)
{
	if (this != &Other)
	{
		// Clone each instance so a copied group is an independent snapshot. Sharing the instance pointers
		// would let a mutation through one group's logic callbacks reach through to the other, which for a
		// group living in sync state means a predicted write corrupting the state it was snapshotted from.
		ActiveModifiers.Reset(Other.ActiveModifiers.Num());
		for (const TSharedPtr<FMovementModifierInstance>& Modifier : Other.ActiveModifiers)
		{
			if (Modifier.IsValid())
			{
				ActiveModifiers.Add(MakeShared<FMovementModifierInstance>(Modifier->Clone()));
			}
		}
	}

	return *this;
}

bool FMovementModifierInstanceGroup::operator==(const FMovementModifierInstanceGroup& Other) const
{
	if (ActiveModifiers.Num() != Other.ActiveModifiers.Num())
	{
		return false;
	}

	for (int32 Index = 0; Index < ActiveModifiers.Num(); ++Index)
	{
		const TSharedPtr<FMovementModifierInstance>& Modifier = ActiveModifiers[Index];
		const TSharedPtr<FMovementModifierInstance>& OtherModifier = Other.ActiveModifiers[Index];
		if (Modifier.IsValid() != OtherModifier.IsValid())
		{
			return false;
		}

		if (Modifier.IsValid() && *Modifier != *OtherModifier)
		{
			return false;
		}
	}

	return true;
}

void FMovementModifierInstanceGroup::ActivateModifiers(TArrayView<const TSharedPtr<FMovementModifierInstance>> ModifiersToActivate, const FMoverSimContext& SimContext, const FMoverTimeStep& TimeStep, const FMoverTickStartData& StartingState, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState)
{
	const FInstancedMovementModifierActivatedParams ActivationParams{ SimContext, TimeStep, StartingState, SyncState, AuxState };

	for (const TSharedPtr<FMovementModifierInstance>& Modifier : ModifiersToActivate)
	{
		// A modifier whose logic never resolved cannot run, so it is dropped rather than held as a
		// permanently inert active entry.
		if (Modifier.IsValid() && Modifier->HasValidLogicAndData())
		{
			ActiveModifiers.Add(Modifier);
			Modifier->OnActivated(ActivationParams);
		}
		else
		{
			UE_LOGF(LogMover, Warning, "Instanced movement modifier could not be activated: missing data or unbound logic.");
		}
	}
}

void FMovementModifierInstanceGroup::DeactivateFinishedModifiers(const FMoverSimContext& SimContext, const FMoverTimeStep& TimeStep, const FMoverTickStartData& StartingState, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState)
{
	// Callbacks run after removal: RemoveAll compacts the array in place, so callbacks run from its predicate could see
	// this group (through SyncState) half-compacted.
	TArray<TSharedPtr<FMovementModifierInstance>, TInlineAllocator<4>> FinishedModifiers;
	ActiveModifiers.RemoveAll([&FinishedModifiers, &TimeStep](const TSharedPtr<FMovementModifierInstance>& Modifier)
		{
			if (!Modifier.IsValid())
			{
				return true;
			}

			if (!Modifier->IsFinished(TimeStep))
			{
				return false;
			}

			FinishedModifiers.Add(Modifier);
			return true;
		});

	const FInstancedMovementModifierDeactivatedParams DeactivationParams{ SimContext, TimeStep, StartingState, SyncState, AuxState, EMovementModifierDeactivationReason::Finished };
	for (const TSharedPtr<FMovementModifierInstance>& Modifier : FinishedModifiers)
	{
		Modifier->OnDeactivated(DeactivationParams);
	}
}

int32 FMovementModifierInstanceGroup::CancelModifiers(TArrayView<const FMoverInstanceHandle> HandlesToCancel, const FMoverSimContext& SimContext, const FMoverTimeStep& TimeStep, const FMoverTickStartData& StartingState, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState)
{
	if (HandlesToCancel.IsEmpty())
	{
		return 0;
	}

	const FInstancedMovementModifierDeactivatedParams DeactivationParams{ SimContext, TimeStep, StartingState, SyncState, AuxState, EMovementModifierDeactivationReason::Cancelled };
	return CancelMatchingModifiers([&HandlesToCancel](const FMovementModifierInstance& Modifier)
		{
			return Modifier.GetHandle().IsValid() && HandlesToCancel.Contains(Modifier.GetHandle());
		},
		DeactivationParams);
}

int32 FMovementModifierInstanceGroup::CancelModifiersWithTag(FGameplayTag TagToCancel, bool bExactMatch, const FMoverSimContext& SimContext, const FMoverTimeStep& TimeStep, const FMoverTickStartData& StartingState, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState)
{
	const FInstancedMovementModifierDeactivatedParams DeactivationParams{ SimContext, TimeStep, StartingState, SyncState, AuxState, EMovementModifierDeactivationReason::Cancelled };
	return CancelMatchingModifiers([TagToCancel, bExactMatch](const FMovementModifierInstance& Modifier)
		{
			return Modifier.HasGameplayTag(TagToCancel, bExactMatch);
		},
		DeactivationParams);
}

int32 FMovementModifierInstanceGroup::CancelMatchingModifiers(TFunctionRef<bool(const FMovementModifierInstance&)> ShouldCancel, const FInstancedMovementModifierDeactivatedParams& DeactivationParams)
{
	if (ActiveModifiers.IsEmpty())
	{
		return 0;
	}

	// Callbacks run after removal, for the same reason as in DeactivateFinishedModifiers.
	TArray<TSharedPtr<FMovementModifierInstance>, TInlineAllocator<4>> CancelledModifiers;
	ActiveModifiers.RemoveAll([&CancelledModifiers, &ShouldCancel](const TSharedPtr<FMovementModifierInstance>& Modifier)
		{
			if (!Modifier.IsValid() || !ShouldCancel(*Modifier))
			{
				return false;
			}

			CancelledModifiers.Add(Modifier);
			return true;
		});

	for (const TSharedPtr<FMovementModifierInstance>& Modifier : CancelledModifiers)
	{
		Modifier->OnDeactivated(DeactivationParams);
	}

	return CancelledModifiers.Num();
}

const FMovementModifierInstance* FMovementModifierInstanceGroup::FindActiveModifier(const FMoverInstanceHandle& Handle) const
{
	if (!Handle.IsValid())
	{
		return nullptr;
	}

	const TSharedPtr<FMovementModifierInstance>* Found = ActiveModifiers.FindByPredicate(
		[&Handle](const TSharedPtr<FMovementModifierInstance>& Modifier)
		{
			return Modifier.IsValid() && Modifier->GetHandle() == Handle;
		});

	return Found ? Found->Get() : nullptr;
}

const FMovementModifierInstance* FMovementModifierInstanceGroup::FindActiveModifierByLogicClass(const UClass* LogicClass) const
{
	if (!LogicClass)
	{
		return nullptr;
	}

	const TSharedPtr<FMovementModifierInstance>* Found = ActiveModifiers.FindByPredicate(
		[LogicClass](const TSharedPtr<FMovementModifierInstance>& Modifier)
		{
			const UClass* ModifierLogicClass = Modifier.IsValid() ? Modifier->GetLogicClass() : nullptr;
			return ModifierLogicClass && ModifierLogicClass->IsChildOf(LogicClass);
		});

	return Found ? Found->Get() : nullptr;
}

bool FMovementModifierInstanceGroup::HasActiveModifierWithTag(FGameplayTag TagToFind, bool bExactMatch) const
{
	for (const TSharedPtr<FMovementModifierInstance>& Modifier : ActiveModifiers)
	{
		if (Modifier.IsValid() && Modifier->HasGameplayTag(TagToFind, bExactMatch))
		{
			return true;
		}
	}

	return false;
}

void FMovementModifierInstanceGroup::GetActiveModifierTags(FGameplayTagContainer& InOutTags) const
{
	for (const TSharedPtr<FMovementModifierInstance>& Modifier : ActiveModifiers)
	{
		if (Modifier.IsValid())
		{
			Modifier->GetGameplayTags(InOutTags);
		}
	}
}

namespace UE::Mover::Private
{
	// The start time identifies an activation across the network: it's replicated, and set once when the activation starts.
	// Without it, an activation the authority replaced with another of the same kind would read as unchanged. The data isn't
	// compared, since an activation's data legitimately changes while it runs.
	static bool IsSameModifierActivation(const FMovementModifierInstance& A, const FMovementModifierInstance& B)
	{
		const FMovementModifierInstancedData* DataA = A.GetData();
		const FMovementModifierInstancedData* DataB = B.GetData();
		return DataA && DataB
			&& A.GetLogicClass() == B.GetLogicClass()
			&& DataA->GetScriptStruct() == DataB->GetScriptStruct()
			&& DataA->StartSimTimeMs == DataB->StartSimTimeMs;
	}
}

void FMovementModifierInstanceGroup::ForEachIndistinguishableActivationCountChange(const FMovementModifierInstanceGroup& Previous, const FMovementModifierInstanceGroup& Current,
	TFunctionRef<void(const FMovementModifierInstance& Key, int32 PreviousCount, int32 CurrentCount)> Func)
{
	using UE::Mover::Private::IsSameModifierActivation;

	TArray<const FMovementModifierInstance*, TInlineAllocator<4>> CheckedKeys;
	auto CountMatching = [](const FMovementModifierInstanceGroup& Group, const FMovementModifierInstance& Key)
		{
			int32 Count = 0;
			for (const TSharedPtr<FMovementModifierInstance>& Modifier : Group.ActiveModifiers)
			{
				if (Modifier.IsValid() && IsSameModifierActivation(*Modifier, Key))
				{
					++Count;
				}
			}
			return Count;
		};

	for (const FMovementModifierInstanceGroup* Group : { &Previous, &Current })
	{
		for (const TSharedPtr<FMovementModifierInstance>& Modifier : Group->ActiveModifiers)
		{
			if (!Modifier.IsValid() || CheckedKeys.ContainsByPredicate([&Modifier](const FMovementModifierInstance* Checked) { return IsSameModifierActivation(*Checked, *Modifier); }))
			{
				continue;
			}
			CheckedKeys.Add(Modifier.Get());

			const int32 PreviousCount = CountMatching(Previous, *Modifier);
			const int32 CurrentCount = CountMatching(Current, *Modifier);
			if (FMath::Max(PreviousCount, CurrentCount) > 1 && PreviousCount != CurrentCount)
			{
				Func(*Modifier, PreviousCount, CurrentCount);
			}
		}
	}
}

bool FMovementModifierInstanceGroup::HasIndistinguishableActivationCountChange(const FMovementModifierInstanceGroup& Previous, const FMovementModifierInstanceGroup& Current)
{
	bool bHasChange = false;
	ForEachIndistinguishableActivationCountChange(Previous, Current,
		[&bHasChange](const FMovementModifierInstance&, int32, int32)
		{
			bHasChange = true;
		});
	return bHasChange;
}

void FMovementModifierInstanceGroup::ApplyActivationChanges(const FMovementModifierInstanceGroup& Previous, const FMovementModifierInstanceGroup& Current, const TArray<TObjectPtr<UMovementModifierLogic>>& RegisteredLogic, const FMoverSimContext& SimContext, const FMoverTimeStep& TimeStep, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState, bool bAsyncOnly)
{
	using UE::Mover::Private::IsSameModifierActivation;

	if (Previous.ActiveModifiers.IsEmpty() && Current.ActiveModifiers.IsEmpty())
	{
		return;
	}

	// Activations with the same key (started in the same substep with the same logic and data type) can't be told apart. Pairing
	// them in order is right while they all continue, but if their number changes, handles and callbacks may go to the wrong one.
	ForEachIndistinguishableActivationCountChange(Previous, Current,
		[](const FMovementModifierInstance& Key, int32 PreviousCount, int32 CurrentCount)
		{
			UE_LOGF(LogMover, Warning, "Instanced movement modifier logic %ls: %d activations with the same data type and start time became %d. They can't be told apart across the network, so handles and OnActivated/OnDeactivated may be attributed to the wrong activation.",
				*GetNameSafe(Key.GetLogicClass()), PreviousCount, CurrentCount);
		});

	// Pair each current activation with the first unpaired previous one that is the same activation.
	TArray<bool> IsPreviousPaired;
	IsPreviousPaired.SetNumZeroed(Previous.ActiveModifiers.Num());

	TArray<TSharedPtr<FMovementModifierInstance>, TInlineAllocator<4>> StartedModifiers;
	for (const TSharedPtr<FMovementModifierInstance>& CurrentModifier : Current.ActiveModifiers)
	{
		if (!CurrentModifier.IsValid())
		{
			continue;
		}

		bool bIsPaired = false;
		for (int32 PreviousIndex = 0; PreviousIndex < Previous.ActiveModifiers.Num(); ++PreviousIndex)
		{
			const TSharedPtr<FMovementModifierInstance>& PreviousModifier = Previous.ActiveModifiers[PreviousIndex];
			if (!IsPreviousPaired[PreviousIndex] && PreviousModifier.IsValid() && IsSameModifierActivation(*CurrentModifier, *PreviousModifier))
			{
				IsPreviousPaired[PreviousIndex] = true;
				bIsPaired = true;

				if (!CurrentModifier->GetHandle().IsValid())
				{
					CurrentModifier->SetHandle(PreviousModifier->GetHandle());
				}

				// A continuing activation keeps the logic it was running on, even if that logic has since been unregistered, as it
				// would where the simulation ticks.
				if (!CurrentModifier->HasValidLogicAndData() && PreviousModifier->GetLogicObject())
				{
					CurrentModifier->ResolveMissingLogicObjects({ PreviousModifier->GetLogicObject() });
				}
				break;
			}
		}

		if (!bIsPaired)
		{
			StartedModifiers.Add(CurrentModifier);
		}
	}

	// Bind every current activation still without logic from the registry, not only those that started: replicated state arrives
	// without logic objects each update, and tag queries on it (e.g. when the owner collects its gameplay tags) only answer for
	// activations with logic bound. Bound in place, since the shared instances are the ones later copies of this state are made from.
	for (const TSharedPtr<FMovementModifierInstance>& CurrentModifier : Current.ActiveModifiers)
	{
		if (CurrentModifier.IsValid() && !CurrentModifier->HasValidLogicAndData())
		{
			CurrentModifier->ResolveMissingLogicObjects(RegisteredLogic);
		}
	}

	TArray<TSharedPtr<FMovementModifierInstance>, TInlineAllocator<4>> EndedModifiers;
	for (int32 PreviousIndex = 0; PreviousIndex < Previous.ActiveModifiers.Num(); ++PreviousIndex)
	{
		if (!IsPreviousPaired[PreviousIndex] && Previous.ActiveModifiers[PreviousIndex].IsValid())
		{
			EndedModifiers.Add(Previous.ActiveModifiers[PreviousIndex]);
		}
	}

	if (StartedModifiers.IsEmpty() && EndedModifiers.IsEmpty())
	{
		return;
	}

	// The callbacks' parameters expect tick start data; on these paths the state being applied stands in for it.
	FMoverTickStartData StartingState;
	StartingState.SyncState = SyncState;
	StartingState.AuxState = AuxState;

	const FInstancedMovementModifierDeactivatedParams DeactivationParams{ SimContext, TimeStep, StartingState, SyncState, AuxState, EMovementModifierDeactivationReason::StateApplied };
	auto CanRunCallbacks = [bAsyncOnly](const FMovementModifierInstance& Modifier)
		{
			return Modifier.HasValidLogicAndData() && (!bAsyncOnly || Modifier.GetLogicObject()->CanRunAsync());
		};

	for (const TSharedPtr<FMovementModifierInstance>& Modifier : EndedModifiers)
	{
		if (Modifier->ResolveMissingLogicObjects(RegisteredLogic) && CanRunCallbacks(*Modifier))
		{
			Modifier->OnDeactivated(DeactivationParams);
		}
	}

	const FInstancedMovementModifierActivatedParams ActivationParams{ SimContext, TimeStep, StartingState, SyncState, AuxState, EMovementModifierActivationReason::StateApplied };
	for (const TSharedPtr<FMovementModifierInstance>& Modifier : StartedModifiers)
	{
		if (CanRunCallbacks(*Modifier))
		{
			Modifier->OnActivated(ActivationParams);
		}
	}
}

void FMovementModifierInstanceGroup::RemoveModifiersWithoutAsyncSupport()
{
	ActiveModifiers.RemoveAll([](const TSharedPtr<FMovementModifierInstance>& Modifier)
		{
			const UMovementModifierLogic* Logic = Modifier.IsValid() ? Modifier->GetLogicObject() : nullptr;
			if (!Logic || Logic->CanRunAsync())
			{
				return false;
			}

			UE_LOGF(LogMover, Warning, "Movement modifier logic %ls doesn't support async execution, so it can't run in this simulation. The modifier is removed.", *Logic->GetClass()->GetName());
			return true;
		});
}

void FMovementModifierInstanceGroup::ResolveMissingLogicObjects(const TArray<TObjectPtr<UMovementModifierLogic>>& RegisteredLogic)
{
	// A modifier whose logic class isn't registered here can't run: every callback would hit an ensure. Remove it.
	// FMovementModifierInstance::ResolveMissingLogicObjects binds the logic if it can, and logs a warning if it can't.
	ActiveModifiers.RemoveAll([&RegisteredLogic](const TSharedPtr<FMovementModifierInstance>& Modifier)
		{
			return !Modifier.IsValid() || !Modifier->ResolveMissingLogicObjects(RegisteredLogic);
		});
}

void FMovementModifierInstanceGroup::OnPreMovement(const FInstancedMovementModifierPreMovementParams& Params) const
{
	for (const TSharedPtr<FMovementModifierInstance>& Modifier : ActiveModifiers)
	{
		if (Modifier.IsValid())
		{
			Modifier->OnPreMovement(Params);
		}
	}
}

void FMovementModifierInstanceGroup::OnPostMovement(const FInstancedMovementModifierPostMovementParams& Params) const
{
	for (const TSharedPtr<FMovementModifierInstance>& Modifier : ActiveModifiers)
	{
		if (Modifier.IsValid())
		{
			Modifier->OnPostMovement(Params);
		}
	}
}

void FMovementModifierInstanceGroup::AddStructReferencedObjects(FReferenceCollector& Collector) const
{
	for (const TSharedPtr<FMovementModifierInstance>& Modifier : ActiveModifiers)
	{
		if (Modifier.IsValid())
		{
			Modifier->AddReferencedObjects(Collector);
		}
	}
}

void FMovementModifierInstanceGroup::Reset()
{
	ActiveModifiers.Reset();
}

bool FMovementModifierInstanceGroup::HasSameContents(const FMovementModifierInstanceGroup& Other) const
{
	// Unlike the struct-based groups, per-instance data is compared too: callers such as the standalone backend skip committing
	// a tick whose state has the same contents, and logic can change its activation's data in place without changing which
	// modifiers are present.
	return *this == Other;
}

bool FMovementModifierInstanceGroup::ShouldReconcile(const FMovementModifierInstanceGroup& AuthorityGroup) const
{
	// Only which modifiers are active is compared, not their data, matching legacy modifiers (layered moves aren't compared at all).
	// Data holds absolute sim times, which differ between machines under independent ticking, so comparing it would correct every
	// frame of an activation.
	// TODO: Revisit reconciliation of modifier data. A restored authority state still carries the authority's start times, so a
	// correction during an activation can end it early on the client. Storing elapsed time instead would let data be compared.
	if (ActiveModifiers.Num() != AuthorityGroup.ActiveModifiers.Num())
	{
		return true;
	}

	for (int32 Index = 0; Index < ActiveModifiers.Num(); ++Index)
	{
		const FMovementModifierInstance* Modifier = ActiveModifiers[Index].Get();
		const FMovementModifierInstance* AuthorityModifier = AuthorityGroup.ActiveModifiers[Index].Get();
		if (!Modifier || !AuthorityModifier)
		{
			if (Modifier != AuthorityModifier)
			{
				return true;
			}

			continue;
		}

		const FMovementModifierInstancedData* Data = Modifier->GetData();
		const FMovementModifierInstancedData* AuthorityData = AuthorityModifier->GetData();
		const UScriptStruct* DataType = Data ? Data->GetScriptStruct() : nullptr;
		const UScriptStruct* AuthorityDataType = AuthorityData ? AuthorityData->GetScriptStruct() : nullptr;
		if (Modifier->GetLogicClass() != AuthorityModifier->GetLogicClass() || DataType != AuthorityDataType)
		{
			return true;
		}
	}

	return false;
}

void FMovementModifierInstanceGroup::NetSerialize(FArchive& Ar, uint8 MaxNumModifiersToSerialize)
{
	// Modifiers past the limit aren't sent, so peers would disagree about them. Warned about, like the other Mover groups.
	UE_CLOGF(Ar.IsSaving() && ActiveModifiers.Num() > MaxNumModifiersToSerialize, LogMover, Warning,
		"Too many instanced movement modifiers (%d!) to net serialize. Clamping to %d",
		ActiveModifiers.Num(), MaxNumModifiersToSerialize);

	uint8 NumModifiers = Ar.IsSaving() ? static_cast<uint8>(FMath::Min<int32>(ActiveModifiers.Num(), MaxNumModifiersToSerialize)) : 0;
	Ar << NumModifiers;

	if (Ar.IsSaving())
	{
		for (uint8 Index = 0; Index < NumModifiers && !Ar.IsError(); ++Index)
		{
			ActiveModifiers[Index]->NetSerialize(Ar);
		}

		return;
	}

	ActiveModifiers.SetNum(NumModifiers);

	int32 NumLoadedModifiers = 0;
	for (uint8 Index = 0; Index < NumModifiers && !Ar.IsError(); ++Index)
	{
		ActiveModifiers[Index] = MakeShared<FMovementModifierInstance>();
		ActiveModifiers[Index]->NetSerialize(Ar);

		if (!Ar.IsError())
		{
			++NumLoadedModifiers;
		}
	}

	// On an archive error, drop the modifier that failed to load and the slots after it, which were never filled.
	// A partially loaded modifier may have the wrong data type for its logic, and consumers expect no null entries.
	ActiveModifiers.SetNum(NumLoadedModifiers);
}

FString FMovementModifierInstanceGroup::ToSimpleString() const
{
	return FString::Printf(TEXT("FMovementModifierInstanceGroup. Active: %i"), ActiveModifiers.Num());
}
