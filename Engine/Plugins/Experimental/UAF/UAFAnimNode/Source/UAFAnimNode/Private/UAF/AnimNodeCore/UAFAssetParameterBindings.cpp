// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFAssetParameterBindings.h"

#include "AnimNextRigVMAsset.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFBindableUtils.h"
#include "Containers/Set.h"
#include "Misc/ScopeExit.h"
#include "Param/ParamType.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasParameterBindings.h"
#include "UAFAssetInstance.h"
#include "UObject/PropertyVisitor.h"
#include "UObject/UnrealType.h"
#include "Variables/UAFVariableScope.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAssetParameterBindings)

namespace UE::UAF::Private
{
	// True if InDesc holds a single bindable, rather than a container of them or another type.
	static bool IsBindableEntry(const FPropertyBagPropertyDesc& InDesc)
	{
		const UScriptStruct* ValueStruct = Cast<UScriptStruct>(InDesc.ValueTypeObject);
		return InDesc.ValueType == EPropertyBagPropertyType::Struct
			&& InDesc.ContainerTypes.IsEmpty()
			&& ValueStruct != nullptr
			&& ValueStruct->IsChildOf(FBindableValueBase::StaticStruct());
	}

#if WITH_EDITOR
	// The names of the entries in InBindings that have a binding.
	static TArray<FName> GetBoundNames(const FInstancedPropertyBag& InBindings)
	{
		TArray<FName> BoundNames;
		if (const UPropertyBag* BindingsStruct = InBindings.GetPropertyBagStruct())
		{
			for (const FPropertyBagPropertyDesc& BindingDesc : BindingsStruct->GetPropertyDescs())
			{
				TValueOrError<FBindableValueBase*, EPropertyBagResult> Bindable = InBindings.GetValueStruct<FBindableValueBase>(BindingDesc);
				if (Bindable.HasValue() && Bindable.GetValue()->HasBinding())
				{
					BoundNames.Add(BindingDesc.Name);
				}
			}
		}
		return BoundNames;
	}

	// True if InBindings holds exactly the entries of InDescs, in the same order.
	static bool HasSameEntries(const FInstancedPropertyBag& InBindings, TConstArrayView<FPropertyBagPropertyDesc> InDescs)
	{
		const UPropertyBag* BindingsStruct = InBindings.GetPropertyBagStruct();
		const TConstArrayView<FPropertyBagPropertyDesc> ExistingDescs = BindingsStruct != nullptr ? BindingsStruct->GetPropertyDescs() : TConstArrayView<FPropertyBagPropertyDesc>();
		if (ExistingDescs.Num() != InDescs.Num())
		{
			return false;
		}

		for (int32 Index = 0; Index < InDescs.Num(); ++Index)
		{
			if (ExistingDescs[Index].Name != InDescs[Index].Name)
			{
				return false;
			}
		}
		return true;
	}
#endif
}

#if WITH_EDITOR
bool FUAFAssetParameterBindings::Refresh(const UUAFRigVMAsset* InAsset, TArray<FName>* OutDroppedBindings)
{
	using namespace UE::UAF;

	const TArray<FName> BoundBefore = OutDroppedBindings != nullptr ? Private::GetBoundNames(Bindings) : TArray<FName>();
	ON_SCOPE_EXIT
	{
		if (OutDroppedBindings != nullptr)
		{
			const TArray<FName> BoundAfter = Private::GetBoundNames(Bindings);
			for (const FName BoundName : BoundBefore)
			{
				if (!BoundAfter.Contains(BoundName))
				{
					OutDroppedBindings->Add(BoundName);
				}
			}
		}
	};

	// No asset, or an asset with no variables, has no parameters
	const UPropertyBag* VariablesStruct = InAsset != nullptr ? InAsset->GetInternalVariableDefaults().GetPropertyBagStruct() : nullptr;
	if (VariablesStruct == nullptr)
	{
		const bool bChanged = Bindings.GetNumPropertiesInBag() > 0;
		Bindings.Reset();
		return bChanged;
	}

	const FInstancedPropertyBag& VariableDefaults = InAsset->GetInternalVariableDefaults();

	// Carry over existing entries that still match, so they keep their values.
	TArray<FPropertyBagPropertyDesc> NewDescs;
	TSet<FName> NewEntries;
	for (const FPropertyBagPropertyDesc& VariableDesc : VariablesStruct->GetPropertyDescs())
	{
		if (!IsParameter(InAsset->GetVariableScope(VariableDesc.Name)))
		{
			continue;
		}

		const UScriptStruct* BindableStruct = BindableValue::FindBindableStructForProperty(VariableDesc.CachedProperty);
		if (BindableStruct == nullptr)
		{
			continue;
		}

		const FPropertyBagPropertyDesc* ExistingDesc = Bindings.FindPropertyDescByName(VariableDesc.Name);
		if (ExistingDesc != nullptr && ExistingDesc->ValueTypeObject == BindableStruct && Private::IsBindableEntry(*ExistingDesc))
		{
			NewDescs.Add(*ExistingDesc);
		}
		else
		{
			NewDescs.Emplace(VariableDesc.Name, EPropertyBagPropertyType::Struct, BindableStruct);
			NewEntries.Add(VariableDesc.Name);
		}
	}

	if (NewDescs.IsEmpty())
	{
		const bool bChanged = Bindings.GetNumPropertiesInBag() > 0;
		Bindings.Reset();
		return bChanged;
	}

	// Rebuild the bag only when the layout changed, so a no-op refresh leaves the bag untouched.
	bool bChanged = !NewEntries.IsEmpty() || !Private::HasSameEntries(Bindings, NewDescs);
	if (bChanged)
	{
		FInstancedPropertyBag NewBindings;
		NewBindings.AddProperties(NewDescs);
		Bindings.MigrateToNewBagInstance(NewBindings);
	}

	for (const FPropertyBagPropertyDesc& VariableDesc : VariablesStruct->GetPropertyDescs())
	{
		const FPropertyBagPropertyDesc* BindingDesc = Bindings.FindPropertyDescByName(VariableDesc.Name);
		if (BindingDesc == nullptr)
		{
			continue;
		}

		TValueOrError<FBindableValueBase*, EPropertyBagResult> BindableResult = Bindings.GetValueStruct<FBindableValueBase>(*BindingDesc);
		if (!ensure(BindableResult.HasValue()))
		{
			continue;
		}

		FBindableValueBase& Bindable = *BindableResult.GetValue();
		const UScriptStruct* BindableStruct = CastChecked<UScriptStruct>(BindingDesc->ValueTypeObject);
		const bool bTypeChanged = BindableValue::ConfigureBindableForType(Bindable, BindableStruct, FAnimNextParamType::FromProperty(VariableDesc.CachedProperty));
		const bool bIsNewEntry = NewEntries.Contains(VariableDesc.Name);

		// A variable that changed to another enum, struct or object class keeps its bindable.
		// The bindable's constant was reset to the new type's zero value, and its binding reads the old type.
		if (bTypeChanged && !bIsNewEntry)
		{
			Bindable.ClearBinding();
			bChanged = true;
		}

		if (bTypeChanged || bIsNewEntry)
		{
			const uint8* DefaultValue = VariableDefaults.GetValue().GetMemory() + VariableDesc.CachedProperty->GetOffset_ForInternal();
			BindableValue::SetBindableConstantFromMemory(Bindable, BindableStruct, VariableDesc.CachedProperty, DefaultValue);
		}
	}

	return bChanged;
}
#endif // WITH_EDITOR

namespace UE::UAF
{

#if WITH_EDITOR
bool RefreshParameterBindingsForCompile(FUAFAnimNodeDesc& InDesc, TArray<FName>* OutDroppedBindings)
{
	const IUAFAnimNodeDescHasAsset* HasAsset = Cast<IUAFAnimNodeDescHasAsset>(&InDesc);
	if (HasAsset != nullptr && HasAsset->GetAsset() == nullptr)
	{
		return false;
	}

	return RefreshParameterBindings(InDesc, OutDroppedBindings);
}

bool RefreshParameterBindingsIn(UObject& InOwner, TArray<FName>* OutDroppedBindings)
{
	// The walk reports a desc before the descs nested in it, so refreshing in reverse handles a nested desc before the desc that holds it.
	// A refresh replaces the instanced struct's memory, and the reverse order keeps the nested pointers valid until they are used.
	TArray<FInstancedStruct*> DescStructs;
	InOwner.GetClass()->Visit(&InOwner, [&DescStructs](const FPropertyVisitorContext& Context) -> EPropertyVisitorControlFlow
	{
		const FProperty* Property = Context.Path.Top().Property;
		if (CastField<FObjectPropertyBase>(Property) || CastField<FInterfaceProperty>(Property))
		{
			return EPropertyVisitorControlFlow::StepOver;
		}

		const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
		if (StructProperty != nullptr && StructProperty->Struct == TBaseStructure<FInstancedStruct>::Get() && Context.Data.PropertyData != nullptr)
		{
			FInstancedStruct* InstancedStruct = static_cast<FInstancedStruct*>(const_cast<void*>(Context.Data.PropertyData));
			const UScriptStruct* HeldStruct = InstancedStruct->GetScriptStruct();
			if (HeldStruct != nullptr && HeldStruct->IsChildOf(FUAFAnimNodeDesc::StaticStruct()))
			{
				DescStructs.Add(InstancedStruct);
			}
		}

		return EPropertyVisitorControlFlow::StepInto;
	});

	bool bChanged = false;
	for (int32 Index = DescStructs.Num() - 1; Index >= 0; --Index)
	{
		// Refresh a copy, so Modify runs before the owner changes.
		FInstancedStruct RefreshedStruct = *DescStructs[Index];
		if (RefreshParameterBindingsForCompile(RefreshedStruct.GetMutable<FUAFAnimNodeDesc>(), OutDroppedBindings))
		{
			if (!bChanged)
			{
				InOwner.Modify();
				bChanged = true;
			}
			*DescStructs[Index] = MoveTemp(RefreshedStruct);
		}
	}

	return bChanged;
}
#endif // WITH_EDITOR

void FAssetParameterBindingsInstance::Initialize(const FUAFAssetParameterBindings& InBindings, FUAFAssetInstance& InTarget, FUAFAssetInstance* InSource)
{
	const UPropertyBag* NewBindingsStruct = InBindings.Bindings.GetPropertyBagStruct();
	Bindings = &InBindings.Bindings;
	BindingsStruct = NewBindingsStruct;
	BoundEntries.Reset();
	BoundVariableIndices.Reset();

	const UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(InTarget.GetAssetObject());
	const UPropertyBag* VariablesStruct = Asset != nullptr ? Asset->GetInternalVariableDefaults().GetPropertyBagStruct() : nullptr;
	if (NewBindingsStruct == nullptr || VariablesStruct == nullptr)
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(FAssetParameterBindingsInstance::Initialize);

	TArray<FBoundEntry, TInlineAllocator<8>> ApplyEntries;
	TArray<int32, TInlineAllocator<8>> ApplyVariableIndices;

	TConstArrayView<FPropertyBagPropertyDesc> VariableDescs = VariablesStruct->GetPropertyDescs();
	TConstArrayView<FPropertyBagPropertyDesc> BindingDescs = NewBindingsStruct->GetPropertyDescs();
	const uint8* BindingsMemory = InBindings.Bindings.GetValue().GetMemory();

	for (const FPropertyBagPropertyDesc& BindingDesc : BindingDescs)
	{
		const int32 VariableIndex = Asset->GetVariableIndexByName(BindingDesc.Name);
		if (!VariableDescs.IsValidIndex(VariableIndex) || !IsParameter(Asset->GetVariableScope(BindingDesc.Name)) || !Private::IsBindableEntry(BindingDesc))
		{
			continue;
		}

		const UScriptStruct* BindableStruct = CastChecked<UScriptStruct>(BindingDesc.ValueTypeObject);
		const BindableValue::FEvaluateBindableFn Evaluator = BindableValue::FindBindableEvaluator(BindableStruct);
		if (Evaluator == nullptr)
		{
			continue;
		}

		const FBindableValueBase& Bindable = *reinterpret_cast<const FBindableValueBase*>(BindingsMemory + BindingDesc.CachedProperty->GetOffset_ForInternal());
		const FAnimNextParamType VariableType = FAnimNextParamType::FromPropertyBagPropertyDesc(VariableDescs[VariableIndex]);
		if (FBindableValueBase::GetBindableValueType(BindableStruct, &Bindable) != VariableType)
		{
			// The variable's type changed since the bindings were authored.
			continue;
		}

		ApplyEntries.Add({ BindingDesc.CachedProperty, Evaluator });
		ApplyVariableIndices.Add(VariableIndex);

		if (Bindable.HasBinding())
		{
			if (BoundEntries.IsEmpty())
			{
				BoundEntries.Reserve(BindingDescs.Num());
				BoundVariableIndices.Reserve(BindingDescs.Num());
			}
			BoundEntries.Add({ BindingDesc.CachedProperty, Evaluator });
			BoundVariableIndices.Add(VariableIndex);
		}
	}

	Apply(BindingsMemory, ApplyEntries, ApplyVariableIndices, InTarget, InSource);
}

void FAssetParameterBindingsInstance::Update(FUAFAssetInstance& InTarget, FUAFAssetInstance* InSource) const
{
	if (BoundEntries.IsEmpty())
	{
		return;
	}

	// Only an editor refresh changes the bag layout.
	// Until the owning node is rebuilt, the cached entries no longer address the bag, so hold the last applied values.
	const UPropertyBag* CurrentBindingsStruct = Bindings->GetPropertyBagStruct();
	if (CurrentBindingsStruct == nullptr || CurrentBindingsStruct != BindingsStruct.Get())
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(FAssetParameterBindingsInstance::Update);

	Apply(Bindings->GetValue().GetMemory(), BoundEntries, BoundVariableIndices, InTarget, InSource);
}

void FAssetParameterBindingsInstance::Apply(const uint8* InBindingsMemory, TConstArrayView<FBoundEntry> InEntries, TConstArrayView<int32> InVariableIndices, FUAFAssetInstance& InTarget,
	FUAFAssetInstance* InSource)
{
	InTarget.GetVariables().AccessVariablePropertiesByIndex(InVariableIndices, [InBindingsMemory, InEntries, InSource](int32 InPosition, const FProperty* InProperty, TArrayView<uint8> InData)
	{
		const FBoundEntry& Entry = InEntries[InPosition];
		const FBindableValueBase& Bindable = *reinterpret_cast<const FBindableValueBase*>(InBindingsMemory + Entry.BindableProperty->GetOffset_ForInternal());
		Entry.Evaluator(Bindable, InSource, InProperty, InData.GetData());
	});
}

} // namespace UE::UAF
