// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Handlers/UAFSetVariableNotifyHandler.h"

#include "Animation/AnimSequenceBase.h"
#include "Module/AnimNextModuleInstance.h"
#include "Notifies/UAFSetVariableNotifyState.h"
#include "Notify/UAFNotifyPayload.h"
#include "Param/ParamType.h"
#include "UAFAssetInstance.h"
#include "Variables/AnimNextSharedVariables.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFSetVariableNotifyHandler)

UUAFSetVariableNotifyHandler::UUAFSetVariableNotifyHandler(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetNotifyClass(UUAFSetVariableNotifyState::StaticClass());

	// No class filtering: each span instance targets its own variable, so every instance must fire.
	SetFilterMode(EUAFNotifyFilterMode::FireAll);

	// Fire one frame early from the predicted look-ahead so the queued write lands at this frame begin.
	SetIsImmediate(true);
}

void UUAFSetVariableNotifyHandler::HandleNotifyBegin(UAnimNotifyState* NotifyState, const FUAFNotifyPayload& Payload)
{
	const UUAFSetVariableNotifyState* SetVariableNotify = Cast<UUAFSetVariableNotifyState>(NotifyState);
	FUAFAssetInstance* VariablesOwner = Payload.GetVariablesOwner();
	if (SetVariableNotify == nullptr || VariablesOwner == nullptr)
	{
		return;
	}

	if (!ensureMsgf(!SetVariableNotify->Variable.IsNone(), TEXT("UAF Set Variable Notify: no Variable assigned. Anim: '%s'"), *GetNameSafe(Payload.GetAnimation())))
	{
		return;
	}

	if (!ensureMsgf(SetVariableNotify->Value.IsValid() && SetVariableNotify->Value.GetNumPropertiesInBag() == 1,
		TEXT("UAF Set Variable Notify: Value invalid for '%s'. Anim: '%s'"), *SetVariableNotify->Variable.GetName().ToString(), *GetNameSafe(Payload.GetAnimation())))
	{
		return;
	}

	FAnimNextModuleInstance* ModuleInstance = VariablesOwner->GetRootInstance();
	if (ModuleInstance == nullptr)
	{
		return;
	}

	// Queue the write for the next frame begin so it is observable that whole frame, matching the old begin-execution dispatch.
	ModuleInstance->QueueTaskNextBeginAnimTick([SetVariableNotify, VariablesOwner]()
	{
		const FPropertyBagPropertyDesc& Desc = SetVariableNotify->Value.GetPropertyBagStruct()->GetPropertyDescs()[0];
		const uint8* BagMemory = SetVariableNotify->Value.GetValue().GetMemory();
		const uint8* PropMemory = Desc.CachedProperty->ContainerPtrToValuePtr<uint8>(BagMemory);
		const FAnimNextParamType VarType = FAnimNextParamType::FromPropertyBagPropertyDesc(Desc);

		VariablesOwner->SetVariable(SetVariableNotify->Variable, VarType, TConstArrayView<uint8>(PropMemory, Desc.CachedProperty->GetSize()));
	});
}

void UUAFSetVariableNotifyHandler::HandleNotifyEnd(UAnimNotifyState* NotifyState, const FUAFNotifyPayload& Payload)
{
	const UUAFSetVariableNotifyState* SetVariableNotify = Cast<UUAFSetVariableNotifyState>(NotifyState);
	FUAFAssetInstance* VariablesOwner = Payload.GetVariablesOwner();
	if (SetVariableNotify == nullptr || VariablesOwner == nullptr || SetVariableNotify->Variable.IsNone())
	{
		return;
	}

	// No reset-to-default API on shared variables; source bytes from the asset's defaults bag.
	const UUAFSharedVariables* OwnerAsset = Cast<UUAFSharedVariables>(SetVariableNotify->Variable.GetObject());
	if (!ensureMsgf(OwnerAsset != nullptr, TEXT("UAF Set Variable Notify: variable '%s' is not owned by a shared-variables asset; cannot restore its default."),
		*SetVariableNotify->Variable.GetName().ToString()))
	{
		return;
	}

	// The write cannot touch Input-scope variables (read-only inside UAF, where notifies run),
	// so restore from the Internal/Local defaults first. The Input bag is a fallback.
	auto RestoreFromBag = [&](const FInstancedPropertyBag& Defaults) -> bool
	{
		const UPropertyBag* BagStruct = Defaults.GetPropertyBagStruct();
		const FPropertyBagPropertyDesc* Desc = BagStruct ? BagStruct->FindPropertyDescByName(SetVariableNotify->Variable.GetName()) : nullptr;
		if (Desc == nullptr || Desc->CachedProperty == nullptr)
		{
			return false;
		}

		const uint8* PropMemory = Desc->CachedProperty->ContainerPtrToValuePtr<uint8>(Defaults.GetValue().GetMemory());
		const FAnimNextParamType VarType = FAnimNextParamType::FromPropertyBagPropertyDesc(*Desc);

		return VariablesOwner->SetVariable(SetVariableNotify->Variable, VarType, TConstArrayView<uint8>(PropMemory, Desc->CachedProperty->GetSize())) == EPropertyBagResult::Success;
	};

	if (!RestoreFromBag(OwnerAsset->GetInternalVariableDefaults()))
	{
		RestoreFromBag(OwnerAsset->GetInputVariableDefaults());
	}
}
