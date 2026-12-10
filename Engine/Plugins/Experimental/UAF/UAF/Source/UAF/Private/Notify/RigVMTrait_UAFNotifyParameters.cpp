// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Notify/RigVMTrait_UAFNotifyParameters.h"

#include "EngineLogs.h"
#include "RigVMCore/RigVMMemoryStorage.h"
#include "RigVMCore/RigVMTraitScope.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/PropertyBag.h"

#if WITH_EDITOR
#include "Param/ParamUtils.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMPin.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMTrait_UAFNotifyParameters)

#if WITH_EDITOR
void FRigVMTrait_UAFNotifyParameters::GetProgrammaticPins(URigVMController* InController, int32 InParentPinIndex, const URigVMPin* InTraitPin, const FString& InDefaultValue, FRigVMPinInfoArray& OutPinArray) const
{
	TArray<FPropertyBagPropertyDesc> Descs;
	Descs.Reserve(Parameters.Num());

	for (const FUAFNotifyParameterInfo& Info : Parameters)
	{
		if (!Info.Name.IsNone() && Info.Type.IsValid())
		{
			Descs.Emplace(Info.Name, Info.Type.GetContainerType(), Info.Type.GetValueType(), Info.Type.GetValueTypeObject());
		}
	}

	UE::UAF::FParamUtils::AddOutputPinsFromDescs(Descs, InController, InParentPinIndex, OutPinArray);
}

bool FRigVMTrait_UAFNotifyParameters::ShouldCreatePinForProperty(const FProperty* InProperty) const
{
	// Defer to the base: it hides the trait's own Name property (and any future base-level pins).
	if (!FRigVMTrait::ShouldCreatePinForProperty(InProperty))
	{
		return false;
	}

	// Hide Parameters and NotifyClass. Editor-only state, not pins.
	const FName PropertyName = InProperty->GetFName();
	if (PropertyName == GET_MEMBER_NAME_CHECKED(FRigVMTrait_UAFNotifyParameters, Parameters))
	{
		return false;
	}
	if (PropertyName == GET_MEMBER_NAME_CHECKED(FRigVMTrait_UAFNotifyParameters, NotifyClass))
	{
		return false;
	}
	return true;
}
#endif

void FRigVMTrait_UAFNotifyParameters::PopulateOutputs(const FRigVMTraitScope& InTraitScope, const UObject* InNotifyInstance) const
{
	if (InNotifyInstance == nullptr)
	{
		return;
	}

	TConstArrayView<FRigVMMemoryHandle> Handles = InTraitScope.GetAdditionalMemoryHandles();
	const int32 NumHandles = Handles.Num();
	const int32 NumParameters = Parameters.Num();
	if (NumHandles != NumParameters)
	{
		UE_LOGF(LogAnimation, Error, "FRigVMTrait_UAFNotifyParameters: pin handles (%d) out of sync with parameters (%d). Skipping. See if assets are out of sync.", NumHandles, NumParameters);
		return;
	}

	const UClass* InstanceClass = InNotifyInstance->GetClass();

	for (int32 Index = 0; Index < NumParameters; ++Index)
	{
		const FUAFNotifyParameterInfo& Info = Parameters[Index];
		FRigVMMemoryHandle& Handle = const_cast<FRigVMMemoryHandle&>(Handles[Index]);

		const FProperty* SourceProperty = InstanceClass->FindPropertyByName(Info.Name);
		if (SourceProperty == nullptr)
		{
			continue;
		}

		const FProperty* TargetProperty = Handle.GetProperty();
		if (TargetProperty == nullptr || SourceProperty->GetClass() != TargetProperty->GetClass())
		{
			continue;
		}

		const void* SourceAddress = SourceProperty->ContainerPtrToValuePtr<void>(InNotifyInstance);
		uint8* TargetAddress = Handle.GetOutputData();
		if (SourceAddress == nullptr || TargetAddress == nullptr)
		{
			continue;
		}

		SourceProperty->CopyCompleteValue(TargetAddress, SourceAddress);
	}
}
