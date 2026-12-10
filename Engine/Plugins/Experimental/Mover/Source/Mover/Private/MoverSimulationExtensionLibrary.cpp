// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoverSimulationExtensionLibrary.h"

#include "Blueprint/BlueprintExceptionInfo.h"
#include "MoverSimulationExtension.h"
#include "MoverSimulationTypes.h"
#include "MoverWildcardThunkUtils.h"
#include "StructUtils/UserDefinedStruct.h"
#include "UserDefinedStructSupport.h"

#include <atomic>

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoverSimulationExtensionLibrary)

#define LOCTEXT_NAMESPACE "MoverSimulationExtension"

namespace UE::Mover::Private
{
	using FActiveStep = FMoverSimulationActiveStep;

	static thread_local FActiveStep GActiveStep;

	static uint32 NextStepSerial()
	{
		static std::atomic<uint32> Counter{1};
		uint32 Serial = Counter.fetch_add(1, std::memory_order_relaxed);
		// 0 means "no handle"
		return Serial == 0 ? Counter.fetch_add(1, std::memory_order_relaxed) : Serial;
	}

	static const FActiveStep* Resolve(FMoverSimulationStepHandle StepHandle)
	{
		return (StepHandle.IsSet() && GActiveStep.Handle.Serial == StepHandle.Serial && GActiveStep.Handle.Hook == StepHandle.Hook) ? &GActiveStep : nullptr;
	}

	// Returns the collection selected by SimulationStepData for the active step, for reading. Returns null if it cannot
	// be read in this hook.
	static const FMoverDataCollection* ReadCollection(const FActiveStep& ActiveStep, EMoverSimulationStepData SimulationStepData)
	{
		switch (SimulationStepData)
		{
		case EMoverSimulationStepData::SyncState:
			if (ActiveStep.Pre) { return &ActiveStep.Pre->SyncState.SyncStateCollection; }
			if (ActiveStep.Post) { return &ActiveStep.Post->SyncState.SyncStateCollection; }
			if (ActiveStep.Modifier) { return &ActiveStep.Modifier->SyncState.SyncStateCollection; }
			break;
		case EMoverSimulationStepData::AuxState:
			if (ActiveStep.Pre) { return &ActiveStep.Pre->AuxState.AuxStateCollection; }
			if (ActiveStep.Post) { return &ActiveStep.Post->AuxState.AuxStateCollection; }
			if (ActiveStep.Modifier) { return &ActiveStep.Modifier->AuxState.AuxStateCollection; }
			break;
		case EMoverSimulationStepData::AdditionalOutputData:
			if (ActiveStep.Pre) { return &ActiveStep.Pre->AdditionalOutputData; }
			if (ActiveStep.Post) { return &ActiveStep.Post->AdditionalOutputData; }
			break;
		case EMoverSimulationStepData::ExtensionData:
			if (ActiveStep.Pre) { return &ActiveStep.Pre->ExtensionData; }
			if (ActiveStep.Post) { return &ActiveStep.Post->ExtensionData; }
			break;
		case EMoverSimulationStepData::InputCmd:
			if (ActiveStep.Pre) { return &ActiveStep.Pre->InputCmd.InputCollection; }
			if (ActiveStep.Modifier) { return &ActiveStep.Modifier->InputCmd.InputCollection; }

			break;
		}
		return nullptr;
	}

	// Returns the collection selected by SimulationStepData for the active step, for writing. Returns null if it cannot
	// be written in this hook. The extension data and the input are always read-only. A modifier event can only write
	// the state its native callback can, which is set only in On Post Movement.
	static FMoverDataCollection* WriteCollection(const FActiveStep& ActiveStep, EMoverSimulationStepData SimulationStepData)
	{
		switch (SimulationStepData)
		{
		case EMoverSimulationStepData::SyncState:
			if (ActiveStep.Pre) { return &ActiveStep.Pre->SyncState.SyncStateCollection; }
			if (ActiveStep.Post) { return &ActiveStep.Post->SyncState.SyncStateCollection; }
			if (ActiveStep.Modifier && ActiveStep.Modifier->OutSyncState) { return &ActiveStep.Modifier->OutSyncState->SyncStateCollection; }
			break;
		case EMoverSimulationStepData::AuxState:
			if (ActiveStep.Pre) { return &ActiveStep.Pre->AuxState.AuxStateCollection; }
			if (ActiveStep.Post) { return &ActiveStep.Post->AuxState.AuxStateCollection; }
			if (ActiveStep.Modifier && ActiveStep.Modifier->OutAuxState) { return &ActiveStep.Modifier->OutAuxState->AuxStateCollection; }
			break;
		case EMoverSimulationStepData::AdditionalOutputData:
			if (ActiveStep.Pre) { return &ActiveStep.Pre->AdditionalOutputData; }
			if (ActiveStep.Post) { return &ActiveStep.Post->AdditionalOutputData; }
			break;
		case EMoverSimulationStepData::ExtensionData:
		case EMoverSimulationStepData::InputCmd:
			break;
		}
		return nullptr;
	}

	static bool IsSupportedDataType(const UScriptStruct* DataType)
	{
		if (!DataType)
		{
			return false;
		}
		if (DataType->IsA<UUserDefinedStruct>())
		{
			return true;
		}
		// Reject FMoverDataStructBase itself. A pin of the base type has no data of its own, and the collection would
		// call GetScriptStruct and Clone on it, which only the sub-types implement.
		return DataType->IsChildOf(FMoverDataStructBase::StaticStruct()) && DataType != FMoverDataStructBase::StaticStruct();
	}

	// Copies the struct of exactly DataType from the collection into Target.
	// User-defined structs are stored inside an FMoverUserDefinedDataStruct wrapper.
	// A collection lookup also matches derived types, but this function only accepts an exact match. Copying a derived
	// entry through a parent-typed pin would only return part of it.
	static bool CopyOut(const FMoverDataCollection& Collection, const UScriptStruct* DataType, void* Target)
	{
		if (DataType->IsA<UUserDefinedStruct>())
		{
			if (const FMoverDataStructBase* Found = Collection.FindDataByType(DataType))
			{
				const FMoverUserDefinedDataStruct* Wrapper = static_cast<const FMoverUserDefinedDataStruct*>(Found);
				if (Wrapper->StructInstance.GetScriptStruct() != DataType)
				{
					return false;
				}
				DataType->CopyScriptStruct(Target, Wrapper->StructInstance.GetMemory());
				return true;
			}
			return false;
		}
		if (const FMoverDataStructBase* Found = Collection.FindDataByType(DataType))
		{
			if (Found->GetScriptStruct() != DataType)
			{
				return false;
			}
			DataType->CopyScriptStruct(Target, Found);
			return true;
		}
		return false;
	}

	// Copies Source into the collection's struct of exactly DataType, and adds the struct if it is missing.
	// Fails if the matching entry in the collection has a different type, because the copy would only overwrite part of
	// it.
	static bool CopyIn(FMoverDataCollection& Collection, const UScriptStruct* DataType, const void* Source)
	{
		if (DataType->IsA<UUserDefinedStruct>())
		{
			if (const FMoverDataStructBase* Found = Collection.FindDataByType(DataType))
			{
				if (static_cast<const FMoverUserDefinedDataStruct*>(Found)->StructInstance.GetScriptStruct() != DataType)
				{
					return false;
				}
			}
			FMoverUserDefinedDataStruct Wrapper;
			Wrapper.StructInstance.InitializeAs(DataType, static_cast<const uint8*>(Source));
			Collection.AddDataByCopy(&Wrapper);
			return true;
		}
		if (const FMoverDataStructBase* Found = Collection.FindDataByType(DataType))
		{
			if (Found->GetScriptStruct() != DataType)
			{
				return false;
			}
		}
		Collection.AddDataByCopy(static_cast<const FMoverDataStructBase*>(Source));
		return true;
	}
}

// ---------------------------------------------------------------------------
// FMoverSimulationStepScope
// ---------------------------------------------------------------------------

FMoverSimulationStepScope::FMoverSimulationStepScope(FMoverPreStepContext& Context)
	: Previous(UE::Mover::Private::GActiveStep)
{
	using namespace UE::Mover::Private;
	Handle.Serial = NextStepSerial();
	Handle.Hook = EMoverSimulationStepHook::PreStep;
	GActiveStep = FActiveStep{ Handle, &Context, nullptr };
}

FMoverSimulationStepScope::FMoverSimulationStepScope(FMoverPostStepContext& Context)
	: Previous(UE::Mover::Private::GActiveStep)
{
	using namespace UE::Mover::Private;
	Handle.Serial = NextStepSerial();
	Handle.Hook = EMoverSimulationStepHook::PostStep;
	GActiveStep = FActiveStep{ Handle, nullptr, &Context };
}

FMoverSimulationStepScope::FMoverSimulationStepScope(const FMoverModifierStepContext& Context)
	: Previous(UE::Mover::Private::GActiveStep)
{
	using namespace UE::Mover::Private;
	Handle.Serial = NextStepSerial();
	Handle.Hook = EMoverSimulationStepHook::ModifierEvent;
	GActiveStep = FActiveStep{ Handle, nullptr, nullptr, &Context };
}

FMoverSimulationStepScope::~FMoverSimulationStepScope()
{
	// Restore the step that was active before, so that a scope opened inside another one hands control back to the
	// outer scope.
	UE::Mover::Private::GActiveStep = Previous;
}

// ---------------------------------------------------------------------------
// UMoverSimulationExtensionLibrary
// ---------------------------------------------------------------------------

bool UMoverSimulationExtensionLibrary::IsStepHandleValid(FMoverSimulationStepHandle StepHandle)
{
	return UE::Mover::Private::Resolve(StepHandle) != nullptr;
}

FName UMoverSimulationExtensionLibrary::GetMovementMode(FMoverSimulationStepHandle StepHandle)
{
	using namespace UE::Mover::Private;
	const FActiveStep* ActiveStep = Resolve(StepHandle);
	if (!ActiveStep)
	{
		return NAME_None;
	}
	if (ActiveStep->Pre) { return ActiveStep->Pre->SyncState.MovementMode; }
	if (ActiveStep->Post) { return ActiveStep->Post->SyncState.MovementMode; }
	if (ActiveStep->Modifier) { return ActiveStep->Modifier->SyncState.MovementMode; }
	return NAME_None;
}

bool UMoverSimulationExtensionLibrary::CopyDataFromStep(FMoverSimulationStepHandle StepHandle, EMoverSimulationStepData SimulationStepData, const UScriptStruct* DataType, void* Target)
{
	using namespace UE::Mover::Private;
	const FActiveStep* ActiveStep = Resolve(StepHandle);
	if (!ActiveStep || !Target || !IsSupportedDataType(DataType))
	{
		return false;
	}
	const FMoverDataCollection* Collection = ReadCollection(*ActiveStep, SimulationStepData);
	return Collection && CopyOut(*Collection, DataType, Target);
}

bool UMoverSimulationExtensionLibrary::CopyDataToStep(FMoverSimulationStepHandle StepHandle, EMoverSimulationStepData SimulationStepData, const UScriptStruct* DataType, const void* Source)
{
	using namespace UE::Mover::Private;
	const FActiveStep* ActiveStep = Resolve(StepHandle);
	if (!ActiveStep || !Source || !IsSupportedDataType(DataType))
	{
		return false;
	}
	FMoverDataCollection* Collection = WriteCollection(*ActiveStep, SimulationStepData);
	return Collection && CopyIn(*Collection, DataType, Source);
}

// ---------------------------------------------------------------------------
// Wildcard thunks. The declared functions are never called; the exec versions resolve the wildcard pin's struct type
// and go through CopyDataFromStep / CopyDataToStep.
// ---------------------------------------------------------------------------

namespace UE::Mover::Private
{
	// Reads the wildcard struct pin from the stack. If the pin does not resolve to a supported struct, raises a script
	// exception and returns false.
	static bool StepWildcardStruct(FFrame& Stack, UObject* Context, const TCHAR* FunctionName, void*& OutData, const UScriptStruct*& OutType)
	{
		UE::Mover::Private::StepWildcardParameter(Stack);
		OutData = Stack.MostRecentPropertyAddress;
		const FStructProperty* StructProp = CastField<FStructProperty>(Stack.MostRecentProperty);
		OutType = StructProp ? StructProp->Struct.Get() : nullptr;

		if (!OutData || !StructProp)
		{
			FBlueprintExceptionInfo ExceptionInfo(
				EBlueprintExceptionType::AbortExecution,
				FText::Format(LOCTEXT("StepData_UnresolvedStruct", "{0}: failed to resolve the struct pin"), FText::FromString(FunctionName)));
			FBlueprintCoreDelegates::ThrowScriptException(Context, Stack, ExceptionInfo);
			return false;
		}
		if (!IsSupportedDataType(OutType))
		{
			FBlueprintExceptionInfo ExceptionInfo(
				EBlueprintExceptionType::AbortExecution,
				FText::Format(LOCTEXT("StepData_BadStructType", "{0}: the struct must be a sub-type of MoverDataStructBase (not the base itself) or a user-defined struct"), FText::FromString(FunctionName)));
			FBlueprintCoreDelegates::ThrowScriptException(Context, Stack, ExceptionInfo);
			return false;
		}
		return true;
	}
}

#define MOVER_STEP_GET_THUNK(FunctionName, SimulationStepData) \
	void UMoverSimulationExtensionLibrary::FunctionName(FMoverSimulationStepHandle StepHandle, bool& DidSucceed, int32& TargetAsRawBytes) { checkNoEntry(); } \
	DEFINE_FUNCTION(UMoverSimulationExtensionLibrary::exec##FunctionName) \
	{ \
		P_GET_STRUCT(FMoverSimulationStepHandle, StepHandle); \
		P_GET_UBOOL_REF(DidSucceed); \
		void* Target = nullptr; \
		const UScriptStruct* DataType = nullptr; \
		const bool bResolved = UE::Mover::Private::StepWildcardStruct(Stack, P_THIS, TEXT(#FunctionName), Target, DataType); \
		P_FINISH; \
		DidSucceed = false; \
		if (bResolved) \
		{ \
			P_NATIVE_BEGIN; \
			DidSucceed = CopyDataFromStep(StepHandle, SimulationStepData, DataType, Target); \
			P_NATIVE_END; \
		} \
	}

#define MOVER_STEP_SET_THUNK(FunctionName, SimulationStepData) \
	bool UMoverSimulationExtensionLibrary::FunctionName(FMoverSimulationStepHandle StepHandle, const int32& SourceAsRawBytes) { checkNoEntry(); return false; } \
	DEFINE_FUNCTION(UMoverSimulationExtensionLibrary::exec##FunctionName) \
	{ \
		P_GET_STRUCT(FMoverSimulationStepHandle, StepHandle); \
		void* Source = nullptr; \
		const UScriptStruct* DataType = nullptr; \
		const bool bResolved = UE::Mover::Private::StepWildcardStruct(Stack, P_THIS, TEXT(#FunctionName), Source, DataType); \
		P_FINISH; \
		bool bResult = false; \
		if (bResolved) \
		{ \
			P_NATIVE_BEGIN; \
			bResult = CopyDataToStep(StepHandle, SimulationStepData, DataType, Source); \
			P_NATIVE_END; \
		} \
		*(bool*)RESULT_PARAM = bResult; \
	}

MOVER_STEP_GET_THUNK(K2_GetSyncStateData, EMoverSimulationStepData::SyncState)
MOVER_STEP_SET_THUNK(K2_SetSyncStateData, EMoverSimulationStepData::SyncState)
MOVER_STEP_GET_THUNK(K2_GetAuxStateData, EMoverSimulationStepData::AuxState)
MOVER_STEP_SET_THUNK(K2_SetAuxStateData, EMoverSimulationStepData::AuxState)
MOVER_STEP_GET_THUNK(K2_GetAdditionalOutputData, EMoverSimulationStepData::AdditionalOutputData)
MOVER_STEP_SET_THUNK(K2_SetAdditionalOutputData, EMoverSimulationStepData::AdditionalOutputData)
MOVER_STEP_GET_THUNK(K2_GetExtensionData, EMoverSimulationStepData::ExtensionData)
MOVER_STEP_GET_THUNK(K2_GetInputCmdData, EMoverSimulationStepData::InputCmd)

#undef MOVER_STEP_GET_THUNK
#undef MOVER_STEP_SET_THUNK

#undef LOCTEXT_NAMESPACE
