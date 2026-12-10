// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module/RigVMTrait_UAFEventParameters.h"

#include "AnimNextExecuteContext.h"
#include "EngineLogs.h"
#include "Module/AnimNextModuleContextData.h"
#include "RigVMCore/RigVMMemoryStorage.h"
#include "RigVMCore/RigVMTraitScope.h"
#include "StructUtils/PropertyBag.h"
#include "Variables/UAFVariableTypeConversion.h"

#if WITH_EDITOR
#include "Param/ParamUtils.h"
#include "RigVMFunctions/Execution/RigVMFunction_UserDefinedEvent.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMPin.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMTrait_UAFEventParameters)

void FRigVMTrait_UAFEventParameters::GetEmittedParameterDescs(TAdderReserverRef<FPropertyBagPropertyDesc> OutDescs) const
{
	OutDescs.Reserve(OutDescs.Num() + Parameters.Num());

	TSet<FName, DefaultKeyFuncs<FName>, TInlineSetAllocator<8>> SeenNames;
	for (const FUAFEventParameterInfo& Info : Parameters)
	{
		if (Info.Name.IsNone() || !Info.Type.IsValid())
		{
			continue;
		}

		// A property bag rejects a whole batch holding a duplicate name, which would drop every pin, and the pin count
		// has to match what OnEventExecute sees, so the first declaration of a name wins here
		bool bIsDuplicate = false;
		SeenNames.Add(Info.Name, &bIsDuplicate);
		if (!bIsDuplicate)
		{
			OutDescs.Add(FPropertyBagPropertyDesc(Info.Name, Info.Type.GetContainerType(), Info.Type.GetValueType(), Info.Type.GetValueTypeObject()));
		}
	}
}

#if WITH_EDITOR
bool FRigVMTrait_UAFEventParameters::CanBeAddedToNode(URigVMNode* InNode, FString* OutFailureReason) const
{
	const URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(InNode);
	if (UnitNode == nullptr || UnitNode->GetScriptStruct() != FRigVMFunction_UserDefinedEvent::StaticStruct())
	{
		if (OutFailureReason != nullptr)
		{
			*OutFailureReason = TEXT("Event Parameters can only be added to a User Defined Event");
		}
		return false;
	}
	return true;
}

void FRigVMTrait_UAFEventParameters::GetProgrammaticPins(URigVMController* InController, int32 InParentPinIndex, const URigVMPin* InTraitPin, const FString& InDefaultValue, FRigVMPinInfoArray& OutPinArray) const
{
	FEmittedParameterDescs Descs;
	GetEmittedParameterDescs(Descs);

	UE::UAF::FParamUtils::AddOutputPinsFromDescs(Descs, InController, InParentPinIndex, OutPinArray);
}

bool FRigVMTrait_UAFEventParameters::ShouldCreatePinForProperty(const FProperty* InProperty) const
{
	if (!FRigVMTrait::ShouldCreatePinForProperty(InProperty))
	{
		return false;
	}

	// Parameters is editor state describing the pins, not a pin itself
	return InProperty->GetFName() != GET_MEMBER_NAME_CHECKED(FRigVMTrait_UAFEventParameters, Parameters);
}
#endif

void FRigVMTrait_UAFEventParameters::OnEventExecute(const FRigVMExecuteContext& InContext, const FRigVMTraitScope& InTraitScope) const
{
	FEmittedParameterDescs EmittedParameters;
	GetEmittedParameterDescs(EmittedParameters);

	TConstArrayView<FRigVMMemoryHandle> Handles = InTraitScope.GetAdditionalMemoryHandles();
	if (Handles.Num() != EmittedParameters.Num())
	{
		UE_LOGF(LogAnimation, Error, "FRigVMTrait_UAFEventParameters: pin handles (%d) out of sync with parameters (%d). Skipping. See if assets are out of sync.", Handles.Num(), EmittedParameters.Num());
		return;
	}

	// The trait can be added to a User Defined Event in any RigVM host, but only UAF fills in the module context data
	const FRigVMExtendedExecuteContext* ExtendedContext = InContext.GetExtendedExecuteContext();
	const UScriptStruct* ContextStruct = ExtendedContext != nullptr ? ExtendedContext->GetContextPublicDataStruct() : nullptr;
	if (ContextStruct == nullptr || !ContextStruct->IsChildOf(FAnimNextExecuteContext::StaticStruct()))
	{
		return;
	}

	const FAnimNextExecuteContext& UAFContext = static_cast<const FAnimNextExecuteContext&>(InContext);
	const FAnimNextModuleContextData* ModuleContextData = UAFContext.GetContextDataPtr<FAnimNextModuleContextData>();
	const FInstancedPropertyBag* Arguments = ModuleContextData != nullptr ? ModuleContextData->GetEventArguments() : nullptr;
	const UPropertyBag* ArgumentsStruct = Arguments != nullptr ? Arguments->GetPropertyBagStruct() : nullptr;

	for (int32 ParameterIndex = 0; ParameterIndex < EmittedParameters.Num(); ++ParameterIndex)
	{
		FRigVMMemoryHandle& Handle = const_cast<FRigVMMemoryHandle&>(Handles[ParameterIndex]);
		const FProperty* TargetProperty = Handle.GetProperty();
		uint8* TargetAddress = Handle.GetOutputData();
		if (TargetProperty == nullptr || TargetAddress == nullptr)
		{
			continue;
		}

		// The pin keeps whatever the previous run left in it, so start from the default for runs that don't supply a value
		TargetProperty->ClearValue(TargetAddress);

		const FPropertyBagPropertyDesc& EmittedDesc = EmittedParameters[ParameterIndex];
		const FPropertyBagPropertyDesc* ArgumentDesc = ArgumentsStruct != nullptr ? ArgumentsStruct->FindPropertyDescByName(EmittedDesc.Name) : nullptr;
		if (ArgumentDesc == nullptr || ArgumentDesc->CachedProperty == nullptr)
		{
			continue;
		}

		const void* SourceAddress = ArgumentDesc->CachedProperty->ContainerPtrToValuePtr<void>(Arguments->GetValue().GetMemory());
		if (!UE::UAF::Private::CopyPropertyValueCoerced(ArgumentDesc->CachedProperty, SourceAddress, TargetProperty, TargetAddress))
		{
			UE_LOGF(LogAnimation, Warning, "FRigVMTrait_UAFEventParameters: argument '%ls' can't be converted to the event parameter type.", *EmittedDesc.Name.ToString());
		}
	}
}
