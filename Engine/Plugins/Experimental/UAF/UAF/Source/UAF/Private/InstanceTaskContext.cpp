// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InstanceTaskContext.h"

#include "UAFAssetInstance.h"
#include "Variables/UAFInputVariableReference.h"

namespace UE::UAF
{

FInstanceTaskContext::FInstanceTaskContext(FUAFAssetInstance& InInstance)
	: Instance(InInstance)
{
}

bool FInstanceTaskContext::AccessVariableInternal(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TArrayView<uint8>&)> InFunction) const
{
	// Requalify name-only and stale references (e.g. a component input picked before the
	// system asset was swapped) against the live Input providers before routing
	const FAnimNextVariableReference Variable = Instance.Variables.ResolveNameOnlyInputVariable(InVariable);

	// Input-scope variables never resolve to container storage, and handing out a raw
	// mutable view into the shared Input storage is forbidden; run the mutator under the
	// input context lock instead. Module tasks are the host's scheduled writes (e.g.
	// component pose bindings), so writing Input storage here is sanctioned.
	if (FUAFInstanceVariableData::IsInputDomainVariable(Variable))
	{
		return Instance.Variables.WriteInputVariable(Variable, InType, [&InFunction](TArrayView<uint8> InData)
		{
			InFunction(InData);
		}) == EPropertyBagResult::Success;
	}

	TArrayView<uint8> Data;
	EPropertyBagResult Result = Instance.Variables.AccessVariable(Variable, InType, Data);
	if (Result == EPropertyBagResult::Success)
	{
		InFunction(Data);
		return true;
	}
	return false;
}

bool FInstanceTaskContext::AccessInputVariableInternal(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TArrayView<uint8>)> InFunction) const
{
	const FAnimNextVariableReference Variable = Instance.Variables.ResolveNameOnlyInputVariable(InVariable);
	return FUAFInstanceVariableData::IsInputDomainVariable(Variable)
		&& Instance.Variables.WriteInputVariable(Variable, InType, InFunction) == EPropertyBagResult::Success;
}

bool FInstanceTaskContext::SetVariableInternal(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TConstArrayView<uint8> InNewValue) const
{
	// Requalify name-only and stale references before routing, see AccessVariableInternal
	const FAnimNextVariableReference Variable = Instance.Variables.ResolveNameOnlyInputVariable(InVariable);

	// Module tasks are the host's scheduled writes, so Input-scope targets are sanctioned
	// here; the instance-side API rejects them (Input storage is not container-backed)
	if (FUAFInstanceVariableData::IsInputDomainVariable(Variable))
	{
		return Instance.Variables.SetInputVariable(Variable, InType, InNewValue) == EPropertyBagResult::Success;
	}

	return Instance.Variables.SetVariable(Variable, InType, InNewValue) == EPropertyBagResult::Success;
}

bool FInstanceTaskContext::AccessVariablesStructInternal(const UScriptStruct* InStruct, TFunctionRef<void(FStructView)> InFunction) const
{
	return Instance.Variables.AccessVariablesStructInternal(InStruct, InFunction);
}

};
