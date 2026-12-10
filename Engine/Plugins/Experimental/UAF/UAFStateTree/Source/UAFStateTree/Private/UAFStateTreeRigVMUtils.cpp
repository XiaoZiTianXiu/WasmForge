// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFStateTreeRigVMUtils.h"

#if WITH_EDITOR

#include "AnimNextFunctionReference.h"
#include "AnimNextStateTreeEditorOnlyTypes.h"
#include "AnimNextRigVMAsset.h"
#include "Graph/AnimNextGraphContextData.h"
#include "Graph/AnimNextGraphInstance.h"
#include "StructUtils/PropertyBag.h"
#include "TraitCore/ExecutionContext.h"
#include "RigVMBlueprintGeneratedClass.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "RigVMFunctions/RigVMFunctionDefines.h"
#include "Script/UAFRigVMComponent.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "StateTreeReference.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextSharedVariables.h"

#endif // WITH_EDITOR

namespace UE::UAF::StateTree
{

#if WITH_EDITOR

	bool FUtils::IsBindingOutDated(const FAnimNextFunctionReference& InFunctionRef, FInstancedPropertyBag& DefaultValues, FInstancedPropertyBag& Parameters)
	{
		if (!Parameters.IsValid())
		{
			return false;
		}

		// Perf: walks the asset-registry public-function exports. Called from GetProgrammaticFunctionHeaders during compile — not on a per-tick path.
		const FRigVMGraphFunctionHeader Header = UE::UAF::UncookedOnly::FUtils::ResolveFunctionHeader(InFunctionRef);
		if (!Header.IsValid())
		{
			UE_LOGF(LogAnimation, Warning, "FUtils::IsBindingOutDated: failed to resolve function '%ls' — leaving cached binding as-is.", *InFunctionRef.GetDisplayName());
			return false;
		}

		TConstArrayView<FPropertyBagPropertyDesc> CachedDescs = Parameters.GetPropertyBagStruct()->GetPropertyDescs();
		int32 RigVMFunctionBindableArgumentIndex = 0;

		for (const FRigVMGraphFunctionArgument& Argument : Header.Arguments)
		{
			const bool bIsBindable = Argument.Direction == ERigVMPinDirection::Input || Argument.Direction == ERigVMPinDirection::Output;
			if (bIsBindable && !Argument.bIsInputVariable)
			{
				FString CppTypeString = Argument.CPPType.ToString();
				UObject* CppTypeObject = Argument.CPPTypeObject.Get();
				FPropertyBagPropertyDesc PropertyDesc = FRigVMMemoryStorageStruct::GeneratePropertyBagDescriptor(FRigVMPropertyDescription(Argument.Name, CppTypeString, CppTypeObject, Argument.DefaultValue));
				if (Argument.Direction == ERigVMPinDirection::Output)
				{
					// Mirror the flag transformation in RegenerateParameterPropertyBag so the comparison catches legacy bags
					// where the cached desc lacks CPF_OutParm (output would otherwise be treated as input at dispatch).
					PropertyDesc.PropertyFlags &= ~CPF_Edit;
					PropertyDesc.PropertyFlags |= CPF_OutParm;
				}

				if (!CachedDescs.IsValidIndex(RigVMFunctionBindableArgumentIndex) || CachedDescs[RigVMFunctionBindableArgumentIndex] != PropertyDesc)
				{
					return true;
				}

				if (Argument.Direction == ERigVMPinDirection::Output && !(CachedDescs[RigVMFunctionBindableArgumentIndex].PropertyFlags & CPF_OutParm))
				{
					return true;
				}

				TValueOrError<FString, EPropertyBagResult> CachedDefaultValue = DefaultValues.GetValueSerializedString(Argument.Name);
				if (CachedDefaultValue.IsValid() && CachedDefaultValue.GetValue() != Argument.DefaultValue)
				{
					return true;
				}

				RigVMFunctionBindableArgumentIndex++;
			}
		}

		const int32 NumBindableArguments = RigVMFunctionBindableArgumentIndex;
		if (NumBindableArguments != CachedDescs.Num())
		{
			return true;
		}

		return false;
	}

	void FUtils::RegenerateParameterPropertyBag(const FAnimNextFunctionReference& InFunctionRef, FInstancedPropertyBag& DefaultValues, FInstancedPropertyBag& Parameters, int32& ResultIndex)
	{
		// Perf: walks the asset-registry public-function exports. Called on function-pick / asset-reload — not per tick.
		const FRigVMGraphFunctionHeader Header = UE::UAF::UncookedOnly::FUtils::ResolveFunctionHeader(InFunctionRef);
		if (!Header.IsValid())
		{
			UE_LOGF(LogAnimation, Warning, "FUtils::RegenerateParameterPropertyBag: failed to resolve function '%ls' — preserving current parameter bag.", *InFunctionRef.GetDisplayName());
			return;
		}

		// Default values may not have been captured (Ex: old content). Always propagate values in this case.
		bool bDefaultValuesCached = DefaultValues.IsValid();

		// Before we regenerate, get a list of GUIDs for changed values. We will migrate these over current defaults
		TArray<FGuid, TInlineAllocator<4>> ChangedValuePropertyIDs = {};
		ChangedValuePropertyIDs.Reserve(DefaultValues.GetNumPropertiesInBag());
		if (bDefaultValuesCached && ensure(DefaultValues.GetNumPropertiesInBag() == Parameters.GetNumPropertiesInBag()))
		{
			TConstArrayView<FPropertyBagPropertyDesc> CachedDescs = Parameters.GetPropertyBagStruct()->GetPropertyDescs();
			for (int32 CachedDescIndex = 0; CachedDescIndex < CachedDescs.Num(); CachedDescIndex++)
			{
				FName CachedPropertyName = CachedDescs[CachedDescIndex].Name;
				TValueOrError<FString, EPropertyBagResult> CachedValue = Parameters.GetValueSerializedString(CachedPropertyName);
				TValueOrError<FString, EPropertyBagResult> DefaultValue = DefaultValues.GetValueSerializedString(CachedPropertyName);

				if (ensure(CachedValue.IsValid() && DefaultValue.IsValid()))
				{
					if (CachedValue.GetValue() != DefaultValue.GetValue())
					{
						ChangedValuePropertyIDs.Add(CachedDescs[CachedDescIndex].ID);
					}
				}
			}
		}

		// Update defaults, then use that + above GUIDs to selectively update parameters for default values
		DefaultValues.Reset();

		TArray<FPropertyBagPropertyDesc, TInlineAllocator<4>> PropertyDescs;
		TArray<FStringView, TInlineAllocator<4>> DefaultValueStrings;
		PropertyDescs.Reserve(Header.Arguments.Num());
		for (const FRigVMGraphFunctionArgument& Argument : Header.Arguments)
		{
			const bool bIsBindable = Argument.Direction == ERigVMPinDirection::Input || Argument.Direction == ERigVMPinDirection::Output;
			if (bIsBindable && !Argument.bIsInputVariable)
			{
				FString CppTypeString = Argument.CPPType.ToString();
				UObject* CppTypeObject = Argument.CPPTypeObject.Get();
				FPropertyBagPropertyDesc PropertyDesc = FRigVMMemoryStorageStruct::GeneratePropertyBagDescriptor(FRigVMPropertyDescription(Argument.Name, CppTypeString, CppTypeObject, Argument.DefaultValue));
				if (Argument.Direction == ERigVMPinDirection::Output)
				{
					PropertyDesc.PropertyFlags &= ~CPF_Edit;	// Hide the results from the UI
					// Required for distinguishing entries when invoking function itself (needs input/output parameter split)
					PropertyDesc.PropertyFlags |= CPF_OutParm;
					ResultIndex = PropertyDescs.Num();
				}

				PropertyDescs.Add(PropertyDesc);
				DefaultValueStrings.Add(Argument.DefaultValue);
			}
		}

		DefaultValues.AddProperties(PropertyDescs);
		for (int32 PropertyIndex = 0; PropertyIndex < PropertyDescs.Num(); PropertyIndex++)
		{
			DefaultValues.SetValueSerializedString(PropertyDescs[PropertyIndex].Name, DefaultValueStrings[PropertyIndex].GetData());
		}

		if (bDefaultValuesCached)
		{
			Parameters.MigrateToNewBagInstanceWithOverrides(DefaultValues, ChangedValuePropertyIDs);
		}
		else
		{
			Parameters.MigrateToNewBagInstance(DefaultValues);
		}
	}

#endif // WITH_EDITOR

}