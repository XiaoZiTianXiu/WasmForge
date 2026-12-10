// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BindableValue/UAFBindableTypes.h"

#include "BindableValue/UAFBindableUtils.h"
#include "EngineLogs.h"
#include "Misc/AsciiSet.h"
#include "Misc/MemStack.h"
#include "Misc/NotNull.h"
#include "Misc/OutputDeviceNull.h"
#include "Misc/ScopeExit.h"
#include "UAFAssetInstance.h"
#include "Misc/Parse.h"
#include "Param/ParamType.h"
#include "PropertyBindingDataView.h"
#include "PropertyBindingPath.h"
#include "StructUtils/PropertyBag.h"
#include "Templates/Function.h"
#include "UObject/UE5MainStreamObjectVersion.h"
#include "UObject/UnrealType.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/UAFVariableTypeConversion.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFBindableTypes)

//------------------------------------------------------------------------------
// Private helpers
//------------------------------------------------------------------------------

namespace UE::UAF::Private
{
	// Reads the struct variable that Binding's sub-property path starts from, resolves the path against its value, and calls VisitLeaf with the leaf.
	// The leaf memory is scratch memory that is only valid during VisitLeaf.
	// Returns false if the variable can't be read or the path doesn't resolve, otherwise what VisitLeaf returns.
	static bool VisitSubPropertyLeaf(
		const FUAFPropertyBinding& Binding,
		FUAFAssetInstance&         Instance,
		TFunctionRef<bool(TNonNullPtr<const FProperty> LeafProp, const void* LeafMemory)> VisitLeaf)
	{
		const FStructProperty* SourceStructProp = CastField<FStructProperty>(Binding.SourceVariable.ResolveProperty());
		if (!SourceStructProp || !SourceStructProp->Struct)
		{
			return false;
		}

		const UScriptStruct* SourceStruct = SourceStructProp->Struct;
		const int32 StructSize = SourceStruct->GetStructureSize();

		FMemMark Mark(FMemStack::Get());
		uint8* StructMemory = static_cast<uint8*>(FMemStack::Get().Alloc(StructSize, SourceStruct->GetMinAlignment()));
		SourceStruct->InitializeStruct(StructMemory);
		ON_SCOPE_EXIT
		{
			SourceStruct->DestroyStruct(StructMemory);
		};

		const FAnimNextParamType SourceParamType(EPropertyBagPropertyType::Struct, EPropertyBagContainerType::None, SourceStruct);
		const EPropertyBagResult GetResult = Instance.GetVariable(Binding.SourceVariable, SourceParamType, TArrayView<uint8>(StructMemory, StructSize));
		if (GetResult != EPropertyBagResult::Success)
		{
			return false;
		}

		TArray<FPropertyBindingPathIndirection, TInlineAllocator<16>> Indirections;
		const FPropertyBindingDataView DataView(SourceStruct, StructMemory);
		if (!Binding.SubPropertyPath.ResolveIndirectionsWithValue(DataView, Indirections) || Indirections.IsEmpty())
		{
			return false;
		}

		const FPropertyBindingPathIndirection& Leaf = Indirections.Last();
		if (!Leaf.GetProperty() || !Leaf.GetPropertyAddress())
		{
			return false;
		}
		return VisitLeaf(Leaf.GetProperty(), Leaf.GetPropertyAddress());
	}

	// Resolves a SubProperty binding into OutMem (slow path), converting the leaf into TargetProp's type with CopyPropertyValueCoerced, as variable and function bindings do.
	// Returns false if the leaf can't convert.
	static bool ResolveSubPropertyToMem(
		const FUAFPropertyBinding& Binding,
		const FProperty*           TargetProp,
		void*                      OutMem,
		FUAFAssetInstance&         Instance)
	{
		if (!ensure(TargetProp != nullptr))
		{
			return false;
		}

		return VisitSubPropertyLeaf(Binding, Instance, [TargetProp, OutMem](TNonNullPtr<const FProperty> LeafProp, const void* LeafMemory)
		{
			const bool bCopied = CopyPropertyValueCoerced(LeafProp, LeafMemory, TargetProp, OutMem);
			if (!bCopied)
			{
				UE_LOGF(LogAnimation, Warning,
					"ResolveSubPropertyToMem: sub-property leaf '%ls' (%ls) can't convert to target '%ls' (%ls); binding ignored.",
					*LeafProp->GetName(), *LeafProp->GetClass()->GetName(),
					*TargetProp->GetName(), *TargetProp->GetClass()->GetName());
			}
			return bCopied;
		});
	}

	static bool ResolveSubStructPropertyToMem(
		const FUAFPropertyBinding& Binding,
		const UScriptStruct*       ExpectedStruct,
		void*                      OutMem,
		FUAFAssetInstance&         Instance)
	{
		return VisitSubPropertyLeaf(Binding, Instance, [ExpectedStruct, OutMem](TNonNullPtr<const FProperty> LeafProp, const void* LeafMemory)
		{
			const FStructProperty* LeafStructProp = CastField<FStructProperty>(LeafProp.Get());
			if (!LeafStructProp || !LeafStructProp->Struct)
			{
				return false;
			}

			if (!ensureMsgf(LeafStructProp->Struct->IsChildOf(ExpectedStruct),
				TEXT("FBindableStruct SubProperty type mismatch: expected %s, leaf is %s"),
				*ExpectedStruct->GetName(), *LeafStructProp->Struct->GetName()))
			{
				return false;
			}

			// Copy as ExpectedStruct, since a derived leaf is larger than OutMem.
			ExpectedStruct->CopyScriptStruct(OutMem, LeafMemory);
			return true;
		});
	}

	/**
	 * Reads a variable into OutMem, which must hold an already-constructed value of TargetParamType:
	 * the value is copied (deep for containers) into it, converting on type mismatch. TargetProp, when
	 * provided, describes OutMem and spares container conversions from building one from the type.
	 */
	static bool ResolveVariableToMem(
		const FAnimNextVariableReference& SourceVariable,
		const FAnimNextParamType&          TargetParamType,
		void*                              OutMem,
		FUAFAssetInstance&                 Instance,
		const FProperty*                   TargetProp = nullptr)
	{
		const EPropertyBagResult Result = Instance.GetVariable(
			SourceVariable,
			TargetParamType,
			TArrayView<uint8>(static_cast<uint8*>(OutMem), static_cast<int32>(TargetParamType.GetSize())),
			TargetProp);
		return Result == EPropertyBagResult::Success;
	}

	// Reads a struct variable into OutMem, an already-constructed instance of ExpectedStruct.
	// A variable of a struct derived from ExpectedStruct is read as its ExpectedStruct part.
	// The instance resolves the reference, so bare-name and stale references still find their variable.
	static bool ResolveStructVariableToMem(
		const FAnimNextVariableReference& SourceVariable,
		const UScriptStruct*              ExpectedStruct,
		void*                             OutMem,
		FUAFAssetInstance&                Instance)
	{
		const FAnimNextParamType ParamType(EPropertyBagPropertyType::Struct, EPropertyBagContainerType::None, ExpectedStruct);
		const EPropertyBagResult Result = Instance.GetVariable(SourceVariable, ParamType,
			TArrayView<uint8>(static_cast<uint8*>(OutMem), ExpectedStruct->GetStructureSize()));
		if (Result == EPropertyBagResult::TypeMismatch)
		{
			const FStructProperty* SourceStructProp = CastField<FStructProperty>(SourceVariable.ResolveProperty());
			UE_LOGF(LogAnimation, Warning,
				"FBindableStruct: variable '%ls' in '%ls' holds %ls, which can't be read as %ls.",
				*SourceVariable.GetName().ToString(), *GetNameSafe(SourceVariable.GetObject()),
				SourceStructProp ? *GetNameSafe(SourceStructProp->Struct) : TEXT("a non-struct value"), *ExpectedStruct->GetName());
		}
		return Result == EPropertyBagResult::Success;
	}

	/**
	 * Executes a function binding with its arguments and writes its return value into ReturnValue's memory.
	 * Returns false if the instance has no script component, or the call or the copy of its return value fails.
	 */
	static bool TryResolveFunctionBinding(const FUAFPropertyBinding& Binding, FUAFAssetInstance& Instance, FFunctionArg ReturnValue)
	{
		FUAFScriptComponent* ScriptComponent = Instance.TryGetComponent<FUAFScriptComponent>();
		if (ScriptComponent == nullptr)
		{
			UE_LOGF(LogAnimation, Warning, "TryResolveFunctionBinding: instance has no script component to dispatch '%ls'.", *Binding.FunctionCall.GetDebugName());
			return false;
		}

		return Binding.FunctionCall.Call(Instance, *ScriptComponent, MakeArrayView(&ReturnValue, 1));
	}

	// Resolves the binding of a simple bindable, one whose GetValue returns its ConstantValue property's type, into OutMem.
	// OutMem holds a value of ValueType, and ValueProperty describes it.
	// Returns false when there is no binding or it can't be resolved, so the caller uses the constant instead.
	static bool TryResolveSimpleBinding(
		const FBindableValueBase&  Bindable,
		const FAnimNextParamType&  ValueType,
		const FProperty*           ValueProperty,
		void*                      OutMem,
		FUAFAssetInstance&         Instance)
	{
		const FUAFPropertyBinding* Binding = Bindable.GetBinding();
		if (Binding == nullptr)
		{
			return false;
		}

		switch (Binding->SourceType)
		{
		case EUAFBindingSourceType::Variable:
			return !Binding->SourceVariable.IsNone()
				&& ResolveVariableToMem(Binding->SourceVariable, ValueType, OutMem, Instance, ValueProperty);
		case EUAFBindingSourceType::SubProperty:
			return ResolveSubPropertyToMem(*Binding, ValueProperty, OutMem, Instance);
		case EUAFBindingSourceType::Function:
			return !Binding->FunctionCall.IsNone()
				&& TryResolveFunctionBinding(*Binding, Instance, FFunctionArg::TypedReturnValue(ValueProperty, OutMem));
		default:
			checkNoEntry();	// Unsupported binding type
		}

		return false;
	}

	/**
	 * Shared resolution logic for all simple FBindableXxx types (scalars and math structs).
	 * Handles Variable, SubProperty and Function binding modes, falling back to ConstantValue.
	 * ConstantValue's type is used to support numeric conversion & general type safety checks.
	 */
	template<typename T, typename BindableType>
	static T ResolveBindableValue(const BindableType& Bindable, FUAFAssetInstance* Instance)
	{
		if (Bindable.HasBinding() && Instance != nullptr)
		{
			// ConstantValue's property is the typed target for every binding source
			static const FProperty* CachedProp = GetConstantValueProperty<BindableType>();

			T Out{};
			if (TryResolveSimpleBinding(Bindable, FAnimNextParamType::GetType<T>(), CachedProp, &Out, *Instance))
			{
				return Out;
			}
		}

		return Bindable.GetConstantValue();
	}

	const FProperty* FindSimpleValueProperty(const UScriptStruct* InBindableStruct)
	{
		static const TMap<const UScriptStruct*, const FProperty*> ValueProperties = []()
		{
			TMap<const UScriptStruct*, const FProperty*> Map;
			Map.Add(FBindableBool::StaticStruct(), GetConstantValueProperty<FBindableBool>());
			Map.Add(FBindableFloat::StaticStruct(), GetConstantValueProperty<FBindableFloat>());
			Map.Add(FBindableDouble::StaticStruct(), GetConstantValueProperty<FBindableDouble>());
			Map.Add(FBindableInt32::StaticStruct(), GetConstantValueProperty<FBindableInt32>());
			Map.Add(FBindableInt64::StaticStruct(), GetConstantValueProperty<FBindableInt64>());
			Map.Add(FBindableByte::StaticStruct(), GetConstantValueProperty<FBindableByte>());
			Map.Add(FBindableName::StaticStruct(), GetConstantValueProperty<FBindableName>());
			Map.Add(FBindableVector::StaticStruct(), GetConstantValueProperty<FBindableVector>());
			Map.Add(FBindableQuat::StaticStruct(), GetConstantValueProperty<FBindableQuat>());
			Map.Add(FBindableTransform::StaticStruct(), GetConstantValueProperty<FBindableTransform>());
			return Map;
		}();

		return ValueProperties.FindRef(InBindableStruct);
	}

	void ResolveSimpleValueToMem(const FBindableValueBase& InBindable, TNotNull<const FProperty*> InValueProperty, void* OutMemory, FUAFAssetInstance* InInstance)
	{
		if (InBindable.HasBinding() && InInstance != nullptr
			&& TryResolveSimpleBinding(InBindable, FAnimNextParamType::FromProperty(InValueProperty), InValueProperty, OutMemory, *InInstance))
		{
			return;
		}

		InValueProperty->CopyCompleteValue(OutMemory, InValueProperty->ContainerPtrToValuePtr<void>(&InBindable));
	}
	
#if WITH_SERIALIZE_FROM_MISMATCHED_TAG
	/** Resolve a UObject-derived type (UEnum, UScriptStruct, UClass) from a FPropertyTag type parameter. */
	template<typename T>
	T* ResolveTypeFromPropertyTag(const FPropertyTag& Tag)
	{
		const FName TypeName = Tag.GetType().GetParameterName(0);
		if (TypeName.IsNone())
		{
			return nullptr;
		}
		return FindFirstObject<T>(*WriteToString<64>(TypeName), EFindFirstObjectOptions::NativeFirst);
	}
#endif //  WITH_SERIALIZE_FROM_MISMATCHED_TAG

} // namespace UE::UAF::Private

//------------------------------------------------------------------------------
// Simple bindable type GetValue implementations
//------------------------------------------------------------------------------

bool FBindableBool::GetValue(FUAFAssetInstance* Instance) const
{
	return UE::UAF::Private::ResolveBindableValue<bool>(*this, Instance);
}

float FBindableFloat::GetValue(FUAFAssetInstance* Instance) const
{
	return UE::UAF::Private::ResolveBindableValue<float>(*this, Instance);
}

double FBindableDouble::GetValue(FUAFAssetInstance* Instance) const
{
	return UE::UAF::Private::ResolveBindableValue<double>(*this, Instance);
}

int32 FBindableInt32::GetValue(FUAFAssetInstance* Instance) const
{
	return UE::UAF::Private::ResolveBindableValue<int32>(*this, Instance);
}

int64 FBindableInt64::GetValue(FUAFAssetInstance* Instance) const
{
	return UE::UAF::Private::ResolveBindableValue<int64>(*this, Instance);
}

uint8 FBindableByte::GetValue(FUAFAssetInstance* Instance) const
{
	return UE::UAF::Private::ResolveBindableValue<uint8>(*this, Instance);
}

FName FBindableName::GetValue(FUAFAssetInstance* Instance) const
{
	return UE::UAF::Private::ResolveBindableValue<FName>(*this, Instance);
}

FVector FBindableVector::GetValue(FUAFAssetInstance* Instance) const
{
	return UE::UAF::Private::ResolveBindableValue<FVector>(*this, Instance);
}

FQuat FBindableQuat::GetValue(FUAFAssetInstance* Instance) const
{
	return UE::UAF::Private::ResolveBindableValue<FQuat>(*this, Instance);
}

FTransform FBindableTransform::GetValue(FUAFAssetInstance* Instance) const
{
	return UE::UAF::Private::ResolveBindableValue<FTransform>(*this, Instance);
}

//------------------------------------------------------------------------------
// FBindableEnum
//------------------------------------------------------------------------------

int32 FBindableEnum::GetValue(FUAFAssetInstance* Instance) const
{
	const FUAFPropertyBinding* OptBinding = GetBinding();
	if (!OptBinding || !Instance)
	{
		return ConstantValue;
	}
	const FUAFPropertyBinding& ResolvedBinding = *OptBinding;

	// ConstantValue's property is the typed target for the sub-property and function sources
	static const FProperty* CachedProp = UE::UAF::Private::GetConstantValueProperty<FBindableEnum>();
	switch (ResolvedBinding.SourceType)
	{
	case EUAFBindingSourceType::Variable:
		{
			if (ResolvedBinding.SourceVariable.IsNone())
			{
				return ConstantValue;
			}

			const FAnimNextParamType ParamType = GetEnumClass()
				? FAnimNextParamType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, GetEnumClass())
				: FAnimNextParamType(EPropertyBagPropertyType::Byte);

			// The read copies the source enum's underlying value into the int32 below, so it must fit.
			// FByteProperty (uint8 enum) has ElementSize 1; FEnumProperty wraps a numeric property.
			const FProperty* SourceProp = ResolvedBinding.SourceVariable.ResolveProperty();
			if (const FEnumProperty* EnumProp = SourceProp ? CastField<FEnumProperty>(SourceProp) : nullptr)
			{
				if (!ensureMsgf(EnumProp->GetElementSize() <= sizeof(int32),
					TEXT("FBindableEnum: enum '%s' has underlying size %u which exceeds int32; binding ignored"),
					*EnumProp->GetName(), static_cast<uint32>(EnumProp->GetElementSize())))
				{
					return ConstantValue;
				}
			}

			// Zero-init before writing — the source may be smaller than int32 (e.g. uint8 enum)
			// and we must not leave upper bytes as garbage from ConstantValue.
			int32 Out = 0;
			if (!UE::UAF::Private::ResolveVariableToMem(ResolvedBinding.SourceVariable, ParamType, &Out, *Instance))
			{
				return ConstantValue;
			}
			return Out;
		}
	case EUAFBindingSourceType::SubProperty:
		{
			if (ResolvedBinding.SourceVariable.IsNone())
			{
				return ConstantValue;
			}
			int32 Out = 0;
			if (!UE::UAF::Private::ResolveSubPropertyToMem(ResolvedBinding, CachedProp, &Out, *Instance))
			{
				return ConstantValue;
			}
			return Out;
		}
	case EUAFBindingSourceType::Function:
		{
			if (ResolvedBinding.FunctionCall.IsNone())
			{
				return ConstantValue;
			}
			int32 Out = 0;
			if (!UE::UAF::Private::TryResolveFunctionBinding(ResolvedBinding, *Instance, UE::UAF::FFunctionArg::TypedReturnValue(CachedProp, &Out)))
			{
				return ConstantValue;
			}
			return Out;
		}
	default:
		checkNoEntry();
	}

	return ConstantValue;
}

//------------------------------------------------------------------------------
// FBindableStruct
//------------------------------------------------------------------------------

bool FBindableStruct::TryGetBoundValueToMem(
	FUAFAssetInstance*   Instance,
	const UScriptStruct* ExpectedStruct,
	void*                OutMem) const
{
	const FUAFPropertyBinding* OptBinding = GetBinding();
	if (!OptBinding || !Instance)
	{
		return false;
	}

	switch (OptBinding->SourceType)
	{
	case EUAFBindingSourceType::Variable:
		return !OptBinding->SourceVariable.IsNone()
			&& UE::UAF::Private::ResolveStructVariableToMem(OptBinding->SourceVariable, ExpectedStruct, OutMem, *Instance);
	case EUAFBindingSourceType::SubProperty:
		return !OptBinding->SourceVariable.IsNone()
			&& UE::UAF::Private::ResolveSubStructPropertyToMem(*OptBinding, ExpectedStruct, OutMem, *Instance);
	case EUAFBindingSourceType::Function:
		return !OptBinding->FunctionCall.IsNone()
			&& UE::UAF::Private::TryResolveFunctionBinding(*OptBinding, *Instance, UE::UAF::FFunctionArg::StructReturnValue(ExpectedStruct, OutMem));
	default:
		checkNoEntry();
	}

	return false;
}

void FBindableStruct::GetValueToMem(
	FUAFAssetInstance*   Instance,
	const UScriptStruct* ExpectedStruct,
	void*                OutMem) const
{
	if (TryGetBoundValueToMem(Instance, ExpectedStruct, OutMem))
	{
		return;
	}

	// Without a constant, OutMem is reset to ExpectedStruct's default value.
	// A constant of an unrelated struct type is not copied, since its memory has a different layout.
	if (!ConstantValue.IsValid())
	{
		ExpectedStruct->ClearScriptStruct(OutMem);
	}
	else if (ensureMsgf(ConstantValue.GetScriptStruct()->IsChildOf(ExpectedStruct),
		TEXT("FBindableStruct::GetValue type mismatch: expected %s, ConstantValue is %s"),
		*ExpectedStruct->GetName(), *ConstantValue.GetScriptStruct()->GetName()))
	{
		ExpectedStruct->CopyScriptStruct(OutMem, ConstantValue.GetMemory());
	}
}

//------------------------------------------------------------------------------
// FBindableObject
//------------------------------------------------------------------------------

UObject* FBindableObject::GetValue(FUAFAssetInstance* Instance) const
{
	if (!HasBinding() || !Instance)
	{
		return ConstantValue;
	}
	const FUAFPropertyBinding* OptBinding = GetBinding();
	if (!OptBinding)
	{
		return ConstantValue;
	}

	// ConstantValue's property is the typed target for the sub-property and function sources
	static const FProperty* CachedProp = UE::UAF::Private::GetConstantValueProperty<FBindableObject>();
	switch (OptBinding->SourceType)
	{
	case EUAFBindingSourceType::Variable:
		{
			if (OptBinding->SourceVariable.IsNone())
			{
				return ConstantValue;
			}
			const UClass* ResolvedClass = ObjectClass ? ObjectClass.Get() : UObject::StaticClass();
			const FAnimNextParamType ParamType(
				EPropertyBagPropertyType::Object,
				EPropertyBagContainerType::None,
				ResolvedClass);
			TObjectPtr<UObject> Out = nullptr;
			if (!UE::UAF::Private::ResolveVariableToMem(
				OptBinding->SourceVariable, ParamType,
				&Out, *Instance))
			{
				return ConstantValue;
			}
			return Out;
		}
	case EUAFBindingSourceType::SubProperty:
		{
			if (OptBinding->SourceVariable.IsNone())
			{
				return ConstantValue;
			}
			TObjectPtr<UObject> Out = ConstantValue;
			UE::UAF::Private::ResolveSubPropertyToMem(
				*OptBinding, CachedProp, &Out, *Instance);
			return Out;
		}
	case EUAFBindingSourceType::Function:
		{
			if (OptBinding->FunctionCall.IsNone())
			{
				return ConstantValue;
			}
			TObjectPtr<UObject> Out = nullptr;
			if (!UE::UAF::Private::TryResolveFunctionBinding(*OptBinding, *Instance, UE::UAF::FFunctionArg::TypedReturnValue(CachedProp, &Out)))
			{
				return ConstantValue;
			}
			return Out;
		}
	default:
		checkNoEntry();
	}

	return ConstantValue;
}

//------------------------------------------------------------------------------
// FBindableContainer
//------------------------------------------------------------------------------

namespace UE::UAF::Private
{
	static const FName BindableContainerValueName(TEXT("Value"));

	// The container's one value desc in InBag, whatever its type; null if the bag doesn't hold exactly one value
	static const FPropertyBagPropertyDesc* FindContainerValueDesc(const FInstancedPropertyBag& InBag)
	{
		return InBag.GetNumPropertiesInBag() == 1 ? InBag.FindPropertyDescByName(BindableContainerValueName) : nullptr;
	}
}

FBindableContainer::FBindableContainer(const FAnimNextParamType& InType)
	: ContainerType(InType.GetContainerType())
	, ValueType(InType.GetValueType())
	, ValueTypeObject(InType.GetValueTypeObject())
{
	// @TODO: This is designed to support maps / sets. But we lack the backing. There is no current test case so future work.
	ensureMsgf(ContainerType == EPropertyBagContainerType::Array, TEXT("FBindableContainer currently only supports array types, got %s"), *InType.ToString());
	ResetConstantValue();
}

bool FBindableContainer::Serialize(FArchive& Ar)
{
	// Tagged serialization loads the type fields and the bag independently, so remember the declared type to restore it afterwards
	if (Ar.IsLoading())
	{
		TypeBeforeLoad = GetValueType();
	}
	return FBindableValueBase::Serialize(Ar);
}

void FBindableContainer::PostSerialize(const FArchive& Ar)
{
	if (!Ar.IsLoading())
	{
		return;
	}

	// The type declared in code (e.g. by Make<>) wins over the saved one. A container with no declared type keeps what it loaded.
	if (TypeBeforeLoad.IsValid())
	{
		SetValueType(TypeBeforeLoad);
		if (GetValueProperty() == nullptr && !TryConvertConstantValue())
		{
			UE_LOGF(LogAnimation, Warning, "FBindableContainer: the loaded constant can't convert to the declared type %ls; it was reset.",
				*TypeBeforeLoad.ToString());
		}
	}
	TypeBeforeLoad = FAnimNextParamType();
}

FAnimNextParamType FBindableContainer::GetValueType() const
{
	return ContainerType != EPropertyBagContainerType::None
		? FAnimNextParamType(ValueType, ContainerType, ValueTypeObject)
		: FAnimNextParamType();
}

void FBindableContainer::SetValueType(const FAnimNextParamType& InType)
{
	ContainerType = InType.GetContainerType();
	ValueType = InType.GetValueType();
	ValueTypeObject = InType.GetValueTypeObject();
}

bool FBindableContainer::SetDeclaredType(const FAnimNextParamType& InType)
{
	if (InType == GetValueType())
	{
		return false;
	}
	SetValueType(InType);
	if (!TryConvertConstantValue())
	{
		UE_LOGF(LogAnimation, Warning, "FBindableContainer: the constant can't convert to %ls; it was reset.", *InType.ToString());
	}
	return true;
}

const FProperty* FBindableContainer::GetValueProperty() const
{
	const FPropertyBagPropertyDesc* Desc = UE::UAF::Private::FindContainerValueDesc(ConstantValue);
	return Desc && FAnimNextParamType::FromPropertyBagPropertyDesc(*Desc) == GetValueType() ? Desc->CachedProperty : nullptr;
}

const void* FBindableContainer::GetConstantValueMemory() const
{
	const FProperty* ValueProperty = GetValueProperty();
	return ValueProperty ? ValueProperty->ContainerPtrToValuePtr<void>(ConstantValue.GetValue().GetMemory()) : nullptr;
}

void* FBindableContainer::GetMutableConstantValueMemory()
{
	const FProperty* ValueProperty = GetValueProperty();
	return ValueProperty ? ValueProperty->ContainerPtrToValuePtr<void>(ConstantValue.GetMutableValue().GetMemory()) : nullptr;
}

void FBindableContainer::ResetConstantValue()
{
	ConstantValue.Reset();
	if (ContainerType != EPropertyBagContainerType::None)
	{
		ConstantValue.AddProperties({ FPropertyBagPropertyDesc(UE::UAF::Private::BindableContainerValueName, ContainerType, ValueType, ValueTypeObject) });
	}
}

bool FBindableContainer::TryConvertConstantValue()
{
	// Keep the stored value aside while the constant is rebuilt for the container's type
	const FInstancedPropertyBag StoredValue = MoveTemp(ConstantValue);
	ResetConstantValue();

	const FPropertyBagPropertyDesc* StoredDesc = UE::UAF::Private::FindContainerValueDesc(StoredValue);
	if (StoredDesc == nullptr || StoredDesc->CachedProperty == nullptr)
	{
		// Nothing was stored, so nothing is lost
		return true;
	}

	const FProperty* ValueProperty = GetValueProperty();
	const void* StoredMemory = StoredDesc->CachedProperty->ContainerPtrToValuePtr<void>(StoredValue.GetValue().GetMemory());
	if (ValueProperty != nullptr
		&& UE::UAF::Private::CopyPropertyValueCoerced(StoredDesc->CachedProperty, StoredMemory, ValueProperty, GetMutableConstantValueMemory()))
	{
		return true;
	}

	// A failed conversion may have written part of the value
	ResetConstantValue();
	return false;
}

namespace UE::UAF::Private
{
	// Whether a value of InRightHandType can be assigned to InLeftHandType (Left = Right): the same type, or object-like elements
	// whose class is InLeftHandType's element class or a subclass of it. Object-like elements are pointers (or soft paths) of
	// identical layout, so only the class relationship matters.
	static bool CanAssignValueType(const FAnimNextParamType& InLeftHandType, const FAnimNextParamType& InRightHandType)
	{
		if (!InLeftHandType.IsValid() || !InRightHandType.IsValid()
			|| InLeftHandType.GetContainerType() != InRightHandType.GetContainerType()
			|| InLeftHandType.GetValueType() != InRightHandType.GetValueType())
		{
			return false;
		}

		if (InLeftHandType.GetValueTypeObject() == InRightHandType.GetValueTypeObject())
		{
			return true;
		}

		switch (InLeftHandType.GetValueType())
		{
		case EPropertyBagPropertyType::Object:
		case EPropertyBagPropertyType::Class:
		case EPropertyBagPropertyType::SoftObject:
		case EPropertyBagPropertyType::SoftClass:
			{
				const UClass* LeftHandClass = Cast<UClass>(InLeftHandType.GetValueTypeObject());
				const UClass* RightHandClass = Cast<UClass>(InRightHandType.GetValueTypeObject());
				return LeftHandClass && RightHandClass && RightHandClass->IsChildOf(LeftHandClass);
			}
		default:
			return false;
		}
	}
}

bool FBindableContainer::IsReadCompatibleType(const FAnimNextParamType& InType) const
{
	// Reading assigns the held value to InType
	return UE::UAF::Private::CanAssignValueType(InType, GetValueType());
}

bool FBindableContainer::IsWriteCompatibleType(const FAnimNextParamType& InType) const
{
	// Writing assigns a value of InType to the declared type
	return UE::UAF::Private::CanAssignValueType(GetValueType(), InType);
}

void FBindableContainer::GetValueToMem(FUAFAssetInstance* Instance, void* OutMem) const
{
	const FProperty* ValueProperty = GetValueProperty();
	if (ValueProperty == nullptr || OutMem == nullptr)
	{
		return;
	}

	// Every path copies into OutMem through the value property. Ex: So OutMem can never point to an unstable array.
	const FUAFPropertyBinding* OptBinding = GetBinding();
	if (OptBinding && Instance)
	{
		bool bResolved = false;
		switch (OptBinding->SourceType)
		{
		case EUAFBindingSourceType::Variable:
			bResolved = !OptBinding->SourceVariable.IsNone()
				&& UE::UAF::Private::ResolveVariableToMem(OptBinding->SourceVariable, GetValueType(), OutMem, *Instance, ValueProperty);
			break;
		case EUAFBindingSourceType::SubProperty:
			bResolved = !OptBinding->SourceVariable.IsNone()
				&& UE::UAF::Private::ResolveSubPropertyToMem(*OptBinding, ValueProperty, OutMem, *Instance);
			break;
		case EUAFBindingSourceType::Function:
			bResolved = !OptBinding->FunctionCall.IsNone()
				&& UE::UAF::Private::TryResolveFunctionBinding(*OptBinding, *Instance, UE::UAF::FFunctionArg::TypedReturnValue(ValueProperty, OutMem));
			break;
		default:
			checkNoEntry();
		}

		if (bResolved)
		{
			return;
		}
	}

	ValueProperty->CopyCompleteValue(OutMem, GetConstantValueMemory());
}

// Keep in step with FResolvedArguments::Add in UAFFunctionCall.cpp, which resolves every type here into a function argument.
FAnimNextParamType FBindableValueBase::GetBindableValueType(const UScriptStruct* InBindableStruct, const FBindableValueBase* InBindableInstance)
{
	using EValueType = EPropertyBagPropertyType;
	using EContainerType = EPropertyBagContainerType;

	// Reject non-bindable-base types
	if (InBindableStruct == nullptr || !InBindableStruct->IsChildOf(FBindableValueBase::StaticStruct()))
	{
		return FAnimNextParamType();
	}

	// A simple bindable's value has its ConstantValue property's type. Enum/Struct/Object need extra handling to retrieve polymorphic type from the actual bindable instance
	if (const FProperty* SimpleValueProperty = UE::UAF::Private::FindSimpleValueProperty(InBindableStruct))
	{
		return FAnimNextParamType::FromProperty(SimpleValueProperty);
	}

	if (InBindableStruct == FBindableEnum::StaticStruct())
	{
		if (const FBindableEnum* Bindable = static_cast<const FBindableEnum*>(InBindableInstance))
		{
			if (UEnum* EnumClass = Bindable->GetEnumClass())
			{
				return FAnimNextParamType(EValueType::Enum, EContainerType::None, EnumClass);
			}
		}
	}

	if (InBindableStruct == FBindableStruct::StaticStruct())
	{
		if (const FBindableStruct* Bindable = static_cast<const FBindableStruct*>(InBindableInstance))
		{
			if (const UScriptStruct* ValueStruct = Bindable->GetValueStruct())
			{
				return FAnimNextParamType(EValueType::Struct, EContainerType::None, ValueStruct);
			}
		}
	}

	if (InBindableStruct == FBindableObject::StaticStruct())
	{
		UClass* ObjClass = nullptr;
		if (const FBindableObject* Bindable = static_cast<const FBindableObject*>(InBindableInstance))
		{
			ObjClass = Bindable->GetObjectClass();
		}

		return FAnimNextParamType(EValueType::Object, EContainerType::None, ObjClass != nullptr ? ObjClass : UObject::StaticClass());
	}

	if (InBindableStruct == FBindableContainer::StaticStruct())
	{
		const FBindableContainer* Bindable = static_cast<const FBindableContainer*>(InBindableInstance);
		return Bindable ? Bindable->GetValueType() : FAnimNextParamType();
	}

	return FAnimNextParamType();
}

FAnimNextParamType FBindableValueBase::GetBindableValueType(const TInstancedStruct<FBindableValueBase>& InBindable)
{
	return GetBindableValueType(InBindable.GetScriptStruct(), InBindable.GetPtr());
}

#if WITH_EDITORONLY_DATA
UScriptStruct* FBindableValueBase::GetBindableStructForType(const FAnimNextParamType& InType)
{
	using EValueType = EPropertyBagPropertyType;
	using EContainerType = EPropertyBagContainerType;

	if (!InType.IsValid())
	{
		return nullptr;
	}

	// FBindableContainer only supports arrays so far.
	if (InType.GetContainerType() != EContainerType::None)
	{
		return InType.GetContainerType() == EContainerType::Array ? FBindableContainer::StaticStruct() : nullptr;
	}

	switch (InType.GetValueType())
	{
	case EValueType::Bool:		return FBindableBool::StaticStruct();
	case EValueType::Float:		return FBindableFloat::StaticStruct();
	case EValueType::Double:	return FBindableDouble::StaticStruct();
	case EValueType::Int32:		return FBindableInt32::StaticStruct();
	case EValueType::Int64:		return FBindableInt64::StaticStruct();
	case EValueType::Byte:		return FBindableByte::StaticStruct();
	case EValueType::Name:		return FBindableName::StaticStruct();
	case EValueType::Enum:		return FBindableEnum::StaticStruct();
	case EValueType::Object:	return FBindableObject::StaticStruct();
	case EValueType::Struct:
		{
			const UObject* ValueTypeObject = InType.GetValueTypeObject();
			if (ValueTypeObject == TBaseStructure<FVector>::Get())
			{
				return FBindableVector::StaticStruct();
			}
			if (ValueTypeObject == TBaseStructure<FQuat>::Get())
			{
				return FBindableQuat::StaticStruct();
			}
			if (ValueTypeObject == TBaseStructure<FTransform>::Get())
			{
				return FBindableTransform::StaticStruct();
			}
			return FBindableStruct::StaticStruct();
		}
	default:
		return nullptr;
	}
}
#endif // WITH_EDITORONLY_DATA

#if WITH_EDITOR
namespace UE::UAF::Private
{
	// Sets InOutBindable's constant from InText, the text of a RigVM pin default.
	// Leaves the constant unchanged when the text does not import.
	static void ImportPinDefaultValue(TInstancedStruct<FBindableValueBase>& InOutBindable, const FString& InText)
	{
		if (InText.IsEmpty() || !InOutBindable.IsValid())
		{
			return;
		}

		// An enum pin's default is the entry name, which will not import into FBindableEnum's int32 constant.
		if (FBindableEnum* EnumBindable = InOutBindable.GetMutablePtr<FBindableEnum>())
		{
			if (const UEnum* EnumClass = EnumBindable->GetEnumClass())
			{
				const int64 EnumValue = EnumClass->GetValueByNameString(InText);
				if (EnumValue != INDEX_NONE)
				{
					EnumBindable->SetConstantValue(static_cast<int32>(EnumValue));
				}
			}
			return;
		}

		if (FBindableStruct* StructBindable = InOutBindable.GetMutablePtr<FBindableStruct>())
		{
			FInstancedStruct ConstantValue = StructBindable->GetConstantValue();
			if (ConstantValue.IsValid() && ConstantValue.GetScriptStruct()->ImportText(*InText,
				ConstantValue.GetMutableMemory(), nullptr, PPF_None, GLog, TEXT("FunctionArgument")) != nullptr)
			{
				StructBindable->SetConstantValue(MoveTemp(ConstantValue));
			}
			return;
		}

		if (FBindableContainer* ContainerBindable = InOutBindable.GetMutablePtr<FBindableContainer>())
		{
			// Imports into a copy, because a failed import can leave the constant half written.
			FBindableContainer ImportedContainer = *ContainerBindable;
			const FProperty* ValueProperty = ImportedContainer.GetValueProperty();
			if (ValueProperty != nullptr && ValueProperty->ImportText_Direct(*InText, ImportedContainer.GetMutableConstantValueMemory(), nullptr, PPF_None) != nullptr)
			{
				*ContainerBindable = MoveTemp(ImportedContainer);
			}
			return;
		}

		const UScriptStruct* BindableStruct = InOutBindable.GetScriptStruct();
		const FProperty* ConstantValueProperty = BindableStruct == FBindableObject::StaticStruct()
			? GetConstantValueProperty<FBindableObject>()
			: FindSimpleValueProperty(BindableStruct);
		if (ConstantValueProperty == nullptr)
		{
			return;
		}

		// Imports into a copy, because a failed import can leave the constant half written.
		TInstancedStruct<FBindableValueBase> ImportedValue = InOutBindable;
		if (ConstantValueProperty->ImportText_Direct(*InText,
			ConstantValueProperty->ContainerPtrToValuePtr<void>(ImportedValue.GetMutableMemory()), nullptr, PPF_None) != nullptr)
		{
			InOutBindable = MoveTemp(ImportedValue);
		}
	}
}

TInstancedStruct<FBindableValueBase> FBindableValueBase::MakeBindableForType(const FAnimNextParamType& InType, const FString& InPinDefaultValue)
{
	UScriptStruct* BindableStruct = GetBindableStructForType(InType);
	if (BindableStruct == nullptr)
	{
		return TInstancedStruct<FBindableValueBase>();
	}

	TInstancedStruct<FBindableValueBase> Bindable;
	if (BindableStruct == FBindableContainer::StaticStruct())
	{
		Bindable = TInstancedStruct<FBindableValueBase>::Make<FBindableContainer>(InType);
	}
	else
	{
		Bindable.InitializeAsScriptStruct(BindableStruct);
		UE::UAF::BindableValue::ConfigureBindableForType(Bindable.GetMutable(), BindableStruct, InType);
	}

	UE::UAF::Private::ImportPinDefaultValue(Bindable, InPinDefaultValue);
	return Bindable;
}
#endif

//------------------------------------------------------------------------------
// FBindableValueBase — custom serialization
//------------------------------------------------------------------------------

bool FBindableValueBase::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FUE5MainStreamObjectVersion::GUID);

	if (Ar.IsLoading() && Ar.CustomVer(FUE5MainStreamObjectVersion::GUID) < FUE5MainStreamObjectVersion::UAFBindableValueBindingInstancedStruct)
	{
		bool bHasBinding = false;
		Ar << bHasBinding;

		if (bHasBinding)
		{
			FUAFPropertyBinding& LegacyBinding = Binding.InitializeAs();
			FUAFPropertyBinding::StaticStruct()->SerializeItem(Ar, &LegacyBinding, nullptr);
		}
		else
		{
			Binding.Reset();
		}
	}

	return false; // returning false tells UE to continue with default property serialization for remaining members
}

//------------------------------------------------------------------------------
// FBindableValueBase — text export/import helpers
//------------------------------------------------------------------------------

// Text saved before the binding became a reflected property holds it in this field.
static const TCHAR* LegacyBindingFieldName = TEXT("__Binding");

namespace UE::UAF::Private
{
	// Index of the closing quote of the quoted string that opens at QuoteIndex, or INDEX_NONE if it is unterminated.
	static int32 FindClosingQuote(const TCHAR* Text, int32 QuoteIndex)
	{
		FString ParsedString;
		int32 NumCharsRead = 0;
		return FParse::QuotedString(Text + QuoteIndex, ParsedString, &NumCharsRead) ? QuoteIndex + NumCharsRead - 1 : INDEX_NONE;
	}

	// Length of the struct text "(...)" at the start of Buffer, including its closing ')'. Parentheses inside quoted strings
	// don't count. Returns the rest of the buffer's length if Buffer doesn't start with '(' or the text is unterminated.
	static int32 GetStructTextLength(const TCHAR* Buffer)
	{
		if (*Buffer == TCHAR('('))
		{
			int32 Depth = 0;
			for (int32 Index = 0; Buffer[Index]; ++Index)
			{
				const TCHAR Character = Buffer[Index];
				if (Character == TCHAR('"'))
				{
					Index = FindClosingQuote(Buffer, Index);
					if (Index == INDEX_NONE)
					{
						break;
					}
				}
				else if (Character == TCHAR('('))
				{
					++Depth;
				}
				else if (Character == TCHAR(')') && --Depth == 0)
				{
					// Index is the position of the matching ')', and the length counts it too
					return Index + 1;
				}
			}
		}
		return FCString::Strlen(Buffer);
	}

	/**
	 * Removes the top-level `FieldName=<value>` entry from struct text "(A=..,FieldName=..,B=..)" and returns its value.
	 * Nested parentheses and quoted strings inside values are skipped over.
	 */
	static bool ExtractTopLevelField(FString& Text, const TCHAR* FieldName, FString& OutValue)
	{
		const int32 FieldNameLength = FCString::Strlen(FieldName);
		int32 Depth = 0;
		for (int32 Index = 0; Index < Text.Len(); ++Index)
		{
			const TCHAR Character = Text[Index];
			if (Character == TCHAR('"'))
			{
				Index = FindClosingQuote(*Text, Index);
				if (Index == INDEX_NONE)
				{
					return false;
				}
				continue;
			}
			if (Character == TCHAR('('))
			{
				++Depth;
				continue;
			}
			if (Character == TCHAR(')'))
			{
				--Depth;
				continue;
			}

			if (Depth != 1)
			{
				continue;
			}

			// A field name starts a top-level entry: right after the struct's '(' or a ',' separating entries. Depth 1
			// means a '(' was already seen, so Index - 1 is valid.
			const TCHAR PreviousCharacter = Text[Index - 1];
			const bool bStartsEntry = PreviousCharacter == TCHAR('(') || PreviousCharacter == TCHAR(',');
			const bool bMatchesField = bStartsEntry && FCString::Strncmp(*Text + Index, FieldName, FieldNameLength) == 0
				&& Index + FieldNameLength < Text.Len() && Text[Index + FieldNameLength] == TCHAR('=');
			if (!bMatchesField)
			{
				continue;
			}

			// The value starts after the '=' and ends at the entry's ',' or the struct's ')'
			const int32 ValueStart = Index + FieldNameLength + 1;
			int32 ValueEnd = ValueStart;
			int32 ValueDepth = 0;
			for (; ValueEnd < Text.Len(); ++ValueEnd)
			{
				const TCHAR ValueCharacter = Text[ValueEnd];
				if (ValueCharacter == TCHAR('"'))
				{
					ValueEnd = FindClosingQuote(*Text, ValueEnd);
					if (ValueEnd == INDEX_NONE)
					{
						return false;
					}
				}
				else if (ValueCharacter == TCHAR('('))
				{
					++ValueDepth;
				}
				else if (ValueCharacter == TCHAR(')'))
				{
					if (ValueDepth == 0)
					{
						break;
					}
					--ValueDepth;
				}
				else if (ValueCharacter == TCHAR(',') && ValueDepth == 0)
				{
					break;
				}
			}
			OutValue = Text.Mid(ValueStart, ValueEnd - ValueStart);

			// Remove the entry with one separator: the ',' before it, or, for the first entry, the ',' after it
			const bool bIsFirstEntry = PreviousCharacter == TCHAR('(');
			const int32 RemoveStart = bIsFirstEntry ? Index : Index - 1;
			const bool bHasFollowingSeparator = ValueEnd < Text.Len() && Text[ValueEnd] == TCHAR(',');
			const int32 RemoveEnd = (bIsFirstEntry && bHasFollowingSeparator) ? ValueEnd + 1 : ValueEnd;
			Text.RemoveAt(RemoveStart, RemoveEnd - RemoveStart);
			return true;
		}
		return false;
	}
}

// Imports the value of a legacy __Binding field.
// "()" is the marker for no binding.
// Errors go to ErrorText, or to GLog when ErrorText is null.
static void ImportLegacyBindingText(const FString& BindingText, TInstancedStruct<FUAFPropertyBinding>& OutBinding, int32 PortFlags, FOutputDevice* ErrorText)
{
	if (BindingText == TEXT("()"))
	{
		OutBinding.Reset();
		return;
	}

	FUAFPropertyBinding& ImportedBinding = OutBinding.InitializeAs();
	FUAFPropertyBinding::StaticStruct()->ImportText(*BindingText, &ImportedBinding, nullptr, PortFlags, ErrorText != nullptr ? ErrorText : GLog, TEXT("FUAFPropertyBinding"));
}

/** Advances Buffer past the outermost (...) struct text. */
static void AdvancePastStructText(const TCHAR*& Buffer)
{
	Buffer += UE::UAF::Private::GetStructTextLength(Buffer);
}

static constexpr FAsciiSet WhitespaceCharacters(" \t\r\n\v\f");

// Returns true if Buffer holds a plain value that was saved before the property became a bindable.
// For example a float saved as "0.2" that is now loaded into an FBindableFloat.
// Bindable text is always "(Field=...)" where Field is one of the bindable's own properties.
// Anything else is a plain value.
static bool IsPlainValueText(TNotNull<const UScriptStruct*> BindableStruct, const TCHAR* Buffer)
{
	Buffer = FAsciiSet::Skip(Buffer, WhitespaceCharacters);
	if (*Buffer == TCHAR('\0') || *Buffer == TCHAR(')') || *Buffer == TCHAR(','))
	{
		return false;
	}

	// Text without brackets, like "0.2" or "ValueC", can only be a plain value.
	if (*Buffer != TCHAR('('))
	{
		return true;
	}

	// Text in brackets is a plain struct value if its first field is not one of the bindable's properties.
	// A plain struct whose first field has the same name as a bindable property, such as ConstantValue, is read as bindable text.
	const TCHAR* FieldNameStart = FAsciiSet::Skip(Buffer + 1, WhitespaceCharacters);
	TStringBuilder<64> FieldNameText;
	const TCHAR* FieldNameEnd = FPropertyHelpers::ReadToken(FieldNameStart, FieldNameText);
	if (FieldNameEnd == nullptr || FieldNameEnd == FieldNameStart || FieldNameText.ToView() == LegacyBindingFieldName)
	{
		return false;
	}

	const FName FieldName(FieldNameText.ToView(), FNAME_Find);
	return FieldName.IsNone() || BindableStruct->FindPropertyByName(FieldName) == nullptr;
}

// Imports a plain value straight into the bindable's ConstantValue property.
// Returns the text after the value, or nullptr on failure.
static const TCHAR* ImportPlainValueText(FBindableValueBase& Bindable, TNotNull<const FProperty*> ConstantValueProperty,
	const TCHAR* Buffer, UObject* Parent, int32 PortFlags, TNotNull<FOutputDevice*> ErrorText)
{
	return ConstantValueProperty->ImportText_InContainer(Buffer, &Bindable, Parent, PortFlags, ErrorText);
}

// ImportPlainValueText overload for FBindableEnum.
// The old value is an enum entry name, which the int32 ConstantValue property cannot import.
// The text has no enum type name, so EnumClass must already be set, for example by the owner's initializer.
static const TCHAR* ImportPlainValueText(FBindableEnum& Bindable, TNotNull<const FProperty*>,
	const TCHAR* Buffer, UObject*, int32, TNotNull<FOutputDevice*> ErrorText)
{
	UEnum* EnumClass = Bindable.GetEnumClass();
	if (EnumClass == nullptr)
	{
		TStringBuilder<64> Token;
		FPropertyHelpers::ReadToken(FAsciiSet::Skip(Buffer, WhitespaceCharacters), Token, /*bDottedNames=*/true);
		ErrorText->Logf(ELogVerbosity::Warning, TEXT("ImportText (FBindableEnum): No EnumClass to resolve plain value '%s'"), *Token);
		return nullptr;
	}

	int64 EnumValue = 0;
	const TCHAR* Result = UE::CoreUObject::ParseEnumValueFromBuffer(EnumClass, TEXT("FBindableEnum"), Buffer, EnumValue, ErrorText);
	if (Result != nullptr)
	{
		Bindable.SetConstantValue(static_cast<int32>(EnumValue));
	}
	return Result;
}

// ImportPlainValueText overload for FBindableStruct.
// An old struct value has no type name, which the FInstancedStruct ConstantValue property needs, so it is imported as the value struct.
// Unlike SerializeFromMismatchedTag, this cannot detect that the struct type has changed, so the value struct must already be the saved type.
// Structs with a native ImportTextItem, such as FGuid, read their own text even when it has no brackets.
static const TCHAR* ImportPlainValueText(FBindableStruct& Bindable, TNotNull<const FProperty*>,
	const TCHAR* Buffer, UObject* Parent, int32 PortFlags, TNotNull<FOutputDevice*> ErrorText)
{
	Buffer = FAsciiSet::Skip(Buffer, WhitespaceCharacters);

	const UScriptStruct* ValueStruct = Bindable.GetValueStruct();
	if (ValueStruct == nullptr)
	{
		ErrorText->Logf(ELogVerbosity::Warning, TEXT("ImportText (FBindableStruct): No StructClass to resolve plain value"));
		return nullptr;
	}

	FInstancedStruct Value;
	Value.InitializeAs(ValueStruct);
	const TCHAR* Result = ValueStruct->ImportText(Buffer, Value.GetMutableMemory(), Parent, PortFlags, ErrorText, ValueStruct->GetName());
	if (Result != nullptr)
	{
		Bindable.SetConstantValue(MoveTemp(Value));
	}
	return Result;
}

bool FBindableValueBase::ImportBindableText(TNonNullPtr<const UScriptStruct> InStruct, const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText)
{
	using namespace UE::UAF::Private;

	auto StructNameGetter = [InStruct]() { return InStruct->GetName(); };

	Buffer = FAsciiSet::Skip(Buffer, WhitespaceCharacters);

	if (*Buffer == TCHAR('('))
	{
		// Only this struct's own top-level __Binding counts.
		// The Buffer may continue with sibling properties of a parent struct, and nested bindables carry their own __Binding.
		const int32 StructTextLength = GetStructTextLength(Buffer);
		FString StructText = FString::ConstructFromPtrSize(Buffer, StructTextLength);
		FString LegacyBindingText;
		if (ExtractTopLevelField(StructText, LegacyBindingFieldName, LegacyBindingText))
		{
			// Import the text without the legacy field, which is not a property, then import the binding on its own.
			if (InStruct->ImportText(*StructText, this, Parent, PortFlags, ErrorText, StructNameGetter, /*bAllowNativeOverride=*/false) == nullptr)
			{
				Buffer = nullptr;
				return true;
			}

			ImportLegacyBindingText(LegacyBindingText, Binding, PortFlags, ErrorText);
			Buffer += StructTextLength;
			return true;
		}
	}

	Buffer = InStruct->ImportText(Buffer, this, Parent, PortFlags, ErrorText, StructNameGetter, /*bAllowNativeOverride=*/false);
	return true;
}

bool FBindableValueBase::ImportTextItem(const TCHAR*& Buffer, int32 PortFlags,
	UObject* Parent, FOutputDevice* ErrorText)
{
	return ImportBindableText(FBindableValueBase::StaticStruct(), Buffer, PortFlags, Parent, ErrorText);
}

//------------------------------------------------------------------------------
// Per-type ImportTextItem implementations
//------------------------------------------------------------------------------

#define IMPLEMENT_BINDABLE_TEXT_SERIALIZATION(StructType) \
	bool StructType::ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, \
		UObject* Parent, FOutputDevice* ErrorText) \
	{ \
		if (IsPlainValueText(StructType::StaticStruct(), Buffer)) \
		{ \
			static const FProperty* ConstantValueProperty = UE::UAF::Private::GetConstantValueProperty<StructType>(); \
			FOutputDeviceNull NullErrorText; \
			const TCHAR* Result = ImportPlainValueText(*this, ConstantValueProperty, Buffer, Parent, PortFlags, ErrorText ? ErrorText : &NullErrorText); \
			if (Result == nullptr) \
			{ \
				return false; \
			} \
			Binding.Reset(); \
			Buffer = Result; \
			return true; \
		} \
		return ImportBindableText(StructType::StaticStruct(), Buffer, PortFlags, Parent, ErrorText); \
	}

IMPLEMENT_BINDABLE_TEXT_SERIALIZATION(FBindableBool)
IMPLEMENT_BINDABLE_TEXT_SERIALIZATION(FBindableFloat)
IMPLEMENT_BINDABLE_TEXT_SERIALIZATION(FBindableDouble)
IMPLEMENT_BINDABLE_TEXT_SERIALIZATION(FBindableInt32)
IMPLEMENT_BINDABLE_TEXT_SERIALIZATION(FBindableInt64)
IMPLEMENT_BINDABLE_TEXT_SERIALIZATION(FBindableByte)
IMPLEMENT_BINDABLE_TEXT_SERIALIZATION(FBindableName)
IMPLEMENT_BINDABLE_TEXT_SERIALIZATION(FBindableVector)
IMPLEMENT_BINDABLE_TEXT_SERIALIZATION(FBindableQuat)
IMPLEMENT_BINDABLE_TEXT_SERIALIZATION(FBindableTransform)
IMPLEMENT_BINDABLE_TEXT_SERIALIZATION(FBindableEnum)
// Matches text exported from a FAnimNextVariableReference property: its first field is one of the reference's properties.
// The names are listed because CachedGuid is editor-only data and is missing from the struct in other builds.
// Returns false when the value struct is the reference itself, because its plain text looks identical.
// Returns false when the value struct has a field of the same name, because the text is then a plain value of that struct.
static bool IsLegacyVariableReferenceText(const FBindableStruct& Bindable, const TCHAR* Buffer)
{
	const UScriptStruct* ValueStruct = Bindable.GetValueStruct();
	if (ValueStruct == FAnimNextVariableReference::StaticStruct())
	{
		return false;
	}

	Buffer = FAsciiSet::Skip(Buffer, WhitespaceCharacters);
	if (*Buffer != TCHAR('('))
	{
		return false;
	}

	const TCHAR* FieldNameStart = FAsciiSet::Skip(Buffer + 1, WhitespaceCharacters);
	TStringBuilder<64> FieldNameText;
	const TCHAR* FieldNameEnd = FPropertyHelpers::ReadToken(FieldNameStart, FieldNameText);
	if (FieldNameEnd == nullptr || FieldNameEnd == FieldNameStart || *FAsciiSet::Skip(FieldNameEnd, WhitespaceCharacters) != TCHAR('='))
	{
		return false;
	}

	const FStringView FieldNameView = FieldNameText.ToView();
	const bool bIsReferenceField = FieldNameView.Equals(TEXT("Name"), ESearchCase::IgnoreCase)
		|| FieldNameView.Equals(TEXT("Object"), ESearchCase::IgnoreCase)
		|| FieldNameView.Equals(TEXT("CachedGuid"), ESearchCase::IgnoreCase);
	if (!bIsReferenceField)
	{
		return false;
	}

	const FName FieldName(FieldNameView, FNAME_Find);
	return ValueStruct == nullptr || FieldName.IsNone() || ValueStruct->FindPropertyByName(FieldName) == nullptr;
}

bool FBindableStruct::ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText)
{
	// "()" is an empty reference exported against its defaults, or a bindable with every field at its default.
	// The default struct import would keep an existing binding, so clear it here.
	const TCHAR* EmptyTextStart = FAsciiSet::Skip(Buffer, WhitespaceCharacters);
	if (*EmptyTextStart == TCHAR('('))
	{
		const TCHAR* EmptyTextEnd = FAsciiSet::Skip(EmptyTextStart + 1, WhitespaceCharacters);
		if (*EmptyTextEnd == TCHAR(')'))
		{
			ClearBinding();
			Buffer = EmptyTextEnd + 1;
			return true;
		}
	}

	if (IsLegacyVariableReferenceText(*this, Buffer))
	{
		FAnimNextVariableReference Previous;
		const TCHAR* End = FAnimNextVariableReference::StaticStruct()->ImportText(FAsciiSet::Skip(Buffer, WhitespaceCharacters), &Previous, Parent, PortFlags, ErrorText, TEXT("LegacyVariableReference"));
		if (End == nullptr)
		{
			return false;
		}
		ClearBinding();
		if (!Previous.IsNone())
		{
			FUAFPropertyBinding Source;
			Source.SourceVariable = Previous;
			SetBinding(Source);
		}
		Buffer = End;
		return true;
	}

	if (IsPlainValueText(FBindableStruct::StaticStruct(), Buffer))
	{
		static const FProperty* ConstantValueProperty = UE::UAF::Private::GetConstantValueProperty<FBindableStruct>();
		FOutputDeviceNull NullErrorText;
		const TCHAR* Result = ImportPlainValueText(*this, ConstantValueProperty, Buffer, Parent, PortFlags, ErrorText ? ErrorText : &NullErrorText);
		if (Result == nullptr)
		{
			return false;
		}
		Binding.Reset();
		Buffer = Result;
		return true;
	}
	return ImportBindableText(FBindableStruct::StaticStruct(), Buffer, PortFlags, Parent, ErrorText);
}
IMPLEMENT_BINDABLE_TEXT_SERIALIZATION(FBindableObject)

#undef IMPLEMENT_BINDABLE_TEXT_SERIALIZATION

namespace UE::UAF::Private
{
	// Text saved before the container used the default text export holds the constant's value text in this field.
	static const TCHAR* LegacyBindableContainerValuesFieldName = TEXT("Values");

	// Name of FInstancedPropertyBag's protected Value property.
	static const TCHAR* PropertyBagValueFieldName = TEXT("Value");

	// Imports the text "(Value=<layout struct path>(...))" that the default export writes for a bag into InOutBag.
	// The layout struct is generated, and its name hashes the property IDs, so the path may not resolve in this session.
	// The path is skipped and the values are read into InOutBag's own layout instead.
	static bool ImportContainerBagText(FString BagText, FInstancedPropertyBag& InOutBag, UObject* Parent, int32 PortFlags, FOutputDevice* ErrorText)
	{
		FString InstancedStructText;
		if (!ExtractTopLevelField(BagText, PropertyBagValueFieldName, InstancedStructText))
		{
			return true;
		}

		// A struct path without values is "None", which means the bag held no value
		const int32 ValuesStart = InstancedStructText.Find(TEXT("("));
		const UPropertyBag* BagStruct = InOutBag.GetPropertyBagStruct();
		if (ValuesStart == INDEX_NONE || BagStruct == nullptr)
		{
			return true;
		}

		const TCHAR* ValuesPtr = *InstancedStructText + ValuesStart;
		return BagStruct->ImportText(ValuesPtr, InOutBag.GetMutableValue().GetMemory(), Parent, PortFlags, ErrorText, BagStruct->GetName()) != nullptr;
	}
}

bool FBindableContainer::ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText)
{
	// The type declared in code (e.g. by Make<>) wins over the text's, so pasted values convert into it. A container with no
	// declared type takes the text's type.
	const FAnimNextParamType DeclaredType = GetValueType();

	// Only this struct's own top-level fields count: the Buffer may continue with sibling properties of a parent struct
	FString CleanText = FString::ConstructFromPtrSize(Buffer, UE::UAF::Private::GetStructTextLength(Buffer));
	FString LegacyBindingText;
	const bool bHasLegacyBinding = UE::UAF::Private::ExtractTopLevelField(CleanText, LegacyBindingFieldName, LegacyBindingText);
	FString LegacyValuesText;
	const bool bHasLegacyValues = UE::UAF::Private::ExtractTopLevelField(CleanText, UE::UAF::Private::LegacyBindableContainerValuesFieldName, LegacyValuesText);

	// The constant is imported after the type fields because its bag must be rebuilt from them first
	FString ConstantValueText;
	const bool bHasConstantValue = UE::UAF::Private::ExtractTopLevelField(CleanText, GET_MEMBER_NAME_STRING_CHECKED(FBindableContainer, ConstantValue), ConstantValueText);

	const TCHAR* CleanPtr = *CleanText;
	if (FBindableContainer::StaticStruct()->ImportText(CleanPtr, this, Parent, PortFlags, ErrorText, TEXT("FBindableContainer"), /*bAllowNativeOverride=*/false) == nullptr)
	{
		// Only the type fields were imported; the constant still holds the declared type
		SetValueType(DeclaredType);
		return false;
	}

	if (bHasLegacyBinding)
	{
		ImportLegacyBindingText(LegacyBindingText, Binding, PortFlags, ErrorText);
	}

	// Read the values as the text's type.
	// Delta text leaves out a constant that matches the defaults, and then the current constant is kept.
	bool bImportedValues = true;
	if (bHasConstantValue)
	{
		ResetConstantValue();
		bImportedValues = UE::UAF::Private::ImportContainerBagText(MoveTemp(ConstantValueText), ConstantValue, Parent, PortFlags, ErrorText);
	}
	else if (bHasLegacyValues)
	{
		ResetConstantValue();
		if (const FProperty* ValueProperty = GetValueProperty())
		{
			const TCHAR* ValuesPtr = *LegacyValuesText;
			bImportedValues = ValueProperty->ImportText_Direct(ValuesPtr, GetMutableConstantValueMemory(), Parent, PortFlags, ErrorText) != nullptr;
		}
	}

	// Then convert them into the declared type, even if the import failed, so the type never changes
	if (DeclaredType.IsValid() && GetValueType() != DeclaredType)
	{
		SetValueType(DeclaredType);
		if (!TryConvertConstantValue())
		{
			UE_LOGF(LogAnimation, Warning, "FBindableContainer: the pasted values can't convert to the declared type %ls; the constant was reset.",
				*DeclaredType.ToString());
		}
	}
	// A container with no declared type takes the text's type even when the text leaves out the constant, so rebuild the bag for it
	else if (GetValueProperty() == nullptr && !TryConvertConstantValue())
	{
		UE_LOGF(LogAnimation, Warning, "FBindableContainer: the constant can't convert to the pasted type %ls; it was reset.",
			*GetValueType().ToString());
	}

	if (!bImportedValues)
	{
		return false;
	}
	AdvancePastStructText(Buffer);
	return true;
}

#if WITH_SERIALIZE_FROM_MISMATCHED_TAG
/**
* Implements SerializeFromMismatchedTag for bindable types wrapping a POD value.
* Reads the old property value and assigns it to ConstantValue. Binding stays null.
*/
#define IMPLEMENT_BINDABLE_POD_SERIALIZE_FROM_MISMATCHED_TAG(BindableType, ValueType, PropertyTypeName) \
	bool BindableType::SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot) \
	{ \
		if (Tag.Type == PropertyTypeName) \
		{ \
			ValueType OldValue{}; \
			Slot << OldValue; \
			ConstantValue = OldValue; \
			return true; \
		} \
	return false; \
	}

IMPLEMENT_BINDABLE_POD_SERIALIZE_FROM_MISMATCHED_TAG(FBindableFloat, float, NAME_FloatProperty)
IMPLEMENT_BINDABLE_POD_SERIALIZE_FROM_MISMATCHED_TAG(FBindableDouble, double, NAME_DoubleProperty)
IMPLEMENT_BINDABLE_POD_SERIALIZE_FROM_MISMATCHED_TAG(FBindableInt32, int32, NAME_IntProperty)
IMPLEMENT_BINDABLE_POD_SERIALIZE_FROM_MISMATCHED_TAG(FBindableInt64, int64, NAME_Int64Property)
IMPLEMENT_BINDABLE_POD_SERIALIZE_FROM_MISMATCHED_TAG(FBindableByte, uint8, NAME_ByteProperty)
IMPLEMENT_BINDABLE_POD_SERIALIZE_FROM_MISMATCHED_TAG(FBindableName, FName, NAME_NameProperty)

bool FBindableBool::SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot)
{
	if (Tag.Type == NAME_BoolProperty)
	{
		ConstantValue = Tag.BoolVal != 0;
		return true;
	}
	return false;
}

bool FBindableVector::SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot)
{
    if (Tag.GetType().IsStruct(NAME_Vector) || 
        Tag.GetType().IsStruct(NAME_Vector3f) || 
        Tag.GetType().IsStruct(NAME_Vector3d))
    {
        UScriptStruct* OldStruct = UE::UAF::Private::ResolveTypeFromPropertyTag<UScriptStruct>(Tag);
        if (!OldStruct)
        {
            UE_LOGF(LogAnimation, Warning,
                "FBindableVector: could not resolve struct type for property '%ls'",
                *Tag.Name.ToString());
            return false;
        }

        UScriptStruct* CurrentStruct = TBaseStructure<FVector>::Get();
        if (OldStruct == CurrentStruct)
        {
            Slot << ConstantValue;
        }
        else if (OldStruct->GetFName() == NAME_Vector3f)
        {
            FVector3f Temp;
            Slot << Temp;
            ConstantValue = FVector(Temp);
            if constexpr (!std::is_same_v<FVector::FReal, float>)
            {
                UE_LOGF(LogAnimation, Verbose, UTF8TEXT("FBindableVector: float→double promotion for property '%ls'"), *Tag.Name.ToString());
            }
        }
        else if (OldStruct->GetFName() == NAME_Vector3d)
        {
            FVector3d Temp;
            Slot << Temp;
            ConstantValue = FVector(Temp);
            if constexpr (!std::is_same_v<FVector::FReal, double>)
            {
                UE_LOGF(LogAnimation, Verbose, UTF8TEXT("FBindableVector: double→float narrowing for property '%ls'"), *Tag.Name.ToString());
            }
        }
        else
        {
            UE_LOGF(LogAnimation, Warning,
                "FBindableVector: unsupported vector variant '%ls' for property '%ls'",
                *OldStruct->GetName(), *Tag.Name.ToString());
            return false;
        }
        return true;
    }
    return false;
}

bool FBindableQuat::SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot)
{
    if (Tag.GetType().IsStruct(NAME_Quat) || 
        Tag.GetType().IsStruct(NAME_Quat4f) || 
        Tag.GetType().IsStruct(NAME_Quat4d))
    {
        UScriptStruct* OldStruct = UE::UAF::Private::ResolveTypeFromPropertyTag<UScriptStruct>(Tag);
        if (!OldStruct)
        {
            UE_LOGF(LogAnimation, Warning,
                "FBindableQuat: could not resolve struct type for property '%ls'",
                *Tag.Name.ToString());
            return false;
        }

        UScriptStruct* CurrentStruct = TBaseStructure<FQuat>::Get();
        if (OldStruct == CurrentStruct)
        {
            Slot << ConstantValue;
        }
        else if (OldStruct->GetFName() == NAME_Quat4f)
        {
            FQuat4f Temp;
            Slot << Temp;
            ConstantValue = FQuat(Temp);
            if constexpr (!std::is_same_v<FQuat::FReal, float>)
            {
                UE_LOGF(LogAnimation, Verbose, UTF8TEXT("FBindableQuat: float→double promotion for property '%ls'"), *Tag.Name.ToString());
            }
        }
        else if (OldStruct->GetFName() == NAME_Quat4d)
        {
            FQuat4d Temp;
            Slot << Temp;
            ConstantValue = FQuat(Temp);
            if constexpr (!std::is_same_v<FQuat::FReal, double>)
            {
                UE_LOGF(LogAnimation, Verbose, UTF8TEXT("FBindableQuat: double→float narrowing for property '%ls'"), *Tag.Name.ToString());
            }
        }
        else
        {
            UE_LOGF(LogAnimation, Warning,
                "FBindableQuat: unsupported quat variant '%ls' for property '%ls'",
                *OldStruct->GetName(), *Tag.Name.ToString());
            return false;
        }
        return true;
    }
    return false;
}

bool FBindableTransform::SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot)
{
    if (Tag.GetType().IsStruct(NAME_Transform) || 
        Tag.GetType().IsStruct(NAME_Transform3f) || 
        Tag.GetType().IsStruct(NAME_Transform3d))
    {
        UScriptStruct* OldStruct = UE::UAF::Private::ResolveTypeFromPropertyTag<UScriptStruct>(Tag);
        if (!OldStruct)
        {
            UE_LOGF(LogAnimation, Warning,
                "FBindableTransform: could not resolve struct type for property '%ls'",
                *Tag.Name.ToString());
            return false;
        }

        UScriptStruct* CurrentStruct = TBaseStructure<FTransform>::Get();
        if (OldStruct == CurrentStruct)
        {
            CurrentStruct->SerializeItem(Slot, &ConstantValue, nullptr);
        }
        else if (OldStruct->GetFName() == NAME_Transform3f)
        {
            FTransform3f Temp;
            Slot << Temp;
            ConstantValue = FTransform(Temp);
            if constexpr (!std::is_same_v<FTransform::FReal, float>)
            {
                UE_LOGF(LogAnimation, Verbose, UTF8TEXT("FBindableTransform: float→double promotion for property '%ls'"), *Tag.Name.ToString());
            }
        }
        else if (OldStruct->GetFName() == NAME_Transform3d)
        {
            FTransform3d Temp;
            Slot << Temp;
            ConstantValue = FTransform(Temp);
            if constexpr (!std::is_same_v<FTransform::FReal, double>)
            {
                UE_LOGF(LogAnimation, Verbose, UTF8TEXT("FBindableTransform: double→float narrowing for property '%ls'"), *Tag.Name.ToString());
            }
        }
        else
        {
            UE_LOGF(LogAnimation, Warning,
                "FBindableTransform: unsupported transform variant '%ls' for property '%ls'",
                *OldStruct->GetName(), *Tag.Name.ToString());
            return false;
        }
        return true;
    }
    return false;
}

bool FBindableEnum::SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot)
{
	FArchive& Ar = Slot.GetUnderlyingArchive();

	// UE5 enum class: EnumProperty(EnumName(/Script/Module), ByteProperty)
	if (Tag.Type == NAME_EnumProperty)
	{
		FName EnumValueName;
		Slot << EnumValueName;
		EnumClass = UE::UAF::Private::ResolveTypeFromPropertyTag<UEnum>(Tag);
		if (EnumClass)
		{
			const int64 EnumValue = EnumClass->GetValueByName(EnumValueName);
			ConstantValue = (EnumValue != INDEX_NONE) ? static_cast<int32>(EnumValue) : 0;
		}
		else
		{
			UE_LOGF(LogAnimation, Error,
				"FBindableEnum::SerializeFromMismatchedTag: could not resolve enum '%ls' for property '%ls'",
				*WriteToString<64>(Tag.GetType().GetParameterName(0)), *Tag.Name.ToString());
		}
		
		return true;
	}

	// UE4-style byte enum: ByteProperty(EnumName(/Script/Module)), we check Parameter count here to only catch Enum byte properties (regular byte properties have a zero parameter count)
	if (Tag.Type == NAME_ByteProperty && Tag.GetType().GetParameterCount() > 0)
	{
		FName EnumValueName;
		Slot << EnumValueName;
		EnumClass = UE::UAF::Private::ResolveTypeFromPropertyTag<UEnum>(Tag);
		
		if (EnumClass)
		{
			const int64 EnumValue = EnumClass->GetValueByName(EnumValueName);
			ConstantValue = (EnumValue != INDEX_NONE) ? static_cast<int32>(EnumValue) : 0;
		}
		else
		{
			UE_LOGF(LogAnimation, Error,
				"FBindableEnum::SerializeFromMismatchedTag: could not resolve enum '%ls' for property '%ls'",
				*WriteToString<64>(Tag.GetType().GetParameterName(0)), *Tag.Name.ToString());
		}
		
		return true;
	}

	return false;
}

bool FBindableStruct::SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot)
{
	// Keep the old variable as a binding.
	// Leave StructClass as the owner set it.
	// A property that holds the reference itself keeps it as a constant, like the text import does.
	if (GetValueStruct() != FAnimNextVariableReference::StaticStruct()
		&& Tag.GetType().IsStruct(FAnimNextVariableReference::StaticStruct()->GetFName()))
	{
		FAnimNextVariableReference Previous;
		FAnimNextVariableReference::StaticStruct()->SerializeItem(Slot, &Previous, nullptr);
		ClearBinding();
		if (!Previous.IsNone())
		{
			FUAFPropertyBinding Source;
			Source.SourceVariable = Previous;
			SetBinding(Source);
		}
		return true;
	}

	if (Tag.Type == NAME_StructProperty)
	{
		UScriptStruct* OldStructType = UE::UAF::Private::ResolveTypeFromPropertyTag<UScriptStruct>(Tag);
		if (!OldStructType)
		{
			UE_LOGF(LogAnimation, Error,
				"FBindableStruct::SerializeFromMismatchedTag: could not resolve struct '%ls' for property '%ls'",
				*WriteToString<64>(Tag.GetType().GetParameterName(0)), *Tag.Name.ToString());
			return false;
		}
		
		if (StructClass && StructClass != OldStructType)
		{
			UE_LOGF(LogAnimation, Warning,
				"FBindableStruct::SerializeFromMismatchedTag: StructClass changed from '%ls' to '%ls' for property '%ls'",
				*StructClass->GetName(), *OldStructType->GetName(), *Tag.Name.ToString());
		}

		ConstantValue.InitializeAs(OldStructType);
		OldStructType->SerializeItem(Slot, ConstantValue.GetMutableMemory(), nullptr);
		StructClass = OldStructType;
		return true;
	}

	return false;
}

namespace UE::UAF::Private
{
	// Whether a saved array's inner property tag describes the same element layout as InInner, so the payload can be
	// replayed directly into a value of InInner's array
	static bool IsLegacyArrayInnerCompatible(const FPropertyTag& Tag, const FProperty* InInner)
	{
		const FPropertyTypeName SavedInner = Tag.GetType().GetParameter(0);
		if (const FStructProperty* StructInner = CastField<FStructProperty>(InInner))
		{
			return StructInner->Struct && SavedInner.IsStruct(StructInner->Struct->GetFName());
		}
		if (CastField<FObjectProperty>(InInner))
		{
			// Class is not compared: the object property nulls loaded elements that aren't of its class
			return SavedInner.GetName() == NAME_ObjectProperty;
		}
		if (const FByteProperty* ByteInner = CastField<FByteProperty>(InInner))
		{
			// An enum-typed byte serializes its elements as names; a plain byte as raw values
			return SavedInner.GetName() == NAME_ByteProperty && (SavedInner.GetParameterCount() != 0) == (ByteInner->Enum != nullptr);
		}
		return SavedInner.GetName() == InInner->GetID();
	}
}

bool FBindableContainer::SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot)
{
	const FArrayProperty* ValueArrayProperty = CastField<FArrayProperty>(GetValueProperty());
	if (Tag.Type != NAME_ArrayProperty || ValueArrayProperty == nullptr || ValueArrayProperty->Inner == nullptr)
	{
		return false;
	}

	// Legacy TArray<FBindableObject> (independently bindable elements) into an object array: rebuild that layout
	// through a property bag, replay the payload with the same code that wrote it, and keep each element's constant.
	// Per-element bindings cannot be represented on a whole-container binding and are dropped.
	const FObjectPropertyBase* ObjectInner = CastField<FObjectPropertyBase>(ValueArrayProperty->Inner);
	if (ObjectInner && Tag.GetType().GetParameter(0).IsStruct(FBindableObject::StaticStruct()->GetFName()))
	{
		static const FName LegacyName(TEXT("LegacyBindableObjects"));
		FInstancedPropertyBag LegacyBag;
		LegacyBag.AddProperties({ FPropertyBagPropertyDesc(LegacyName, EPropertyBagContainerType::Array, EPropertyBagPropertyType::Struct, FBindableObject::StaticStruct()) });

		const FPropertyBagPropertyDesc* LegacyDesc = LegacyBag.FindPropertyDescByName(LegacyName);
		const FArrayProperty* LegacyArrayProp = LegacyDesc ? CastField<FArrayProperty>(LegacyDesc->CachedProperty) : nullptr;
		if (LegacyArrayProp == nullptr || !LegacyBag.GetMutableValue().IsValid())
		{
			UE_LOGF(LogAnimation, Error,
				"FBindableContainer::SerializeFromMismatchedTag: could not reconstruct the legacy TArray<FBindableObject> layout for property '%ls'; its constant list needs re-authoring.",
				*Tag.Name.ToString());
			return false;
		}

		void* LegacyArrayAddr = LegacyArrayProp->ContainerPtrToValuePtr<void>(LegacyBag.GetMutableValue().GetMemory());
		LegacyArrayProp->SerializeItem(Slot, LegacyArrayAddr, nullptr);

		FScriptArrayHelper LegacyHelper(LegacyArrayProp, LegacyArrayAddr);
		FScriptArrayHelper ValueHelper(ValueArrayProperty, GetMutableConstantValueMemory());
		ValueHelper.Resize(LegacyHelper.Num());
		int32 NumDroppedBindings = 0;
		for (int32 ElementIndex = 0; ElementIndex < LegacyHelper.Num(); ++ElementIndex)
		{
			const FBindableObject& LegacyElement = *reinterpret_cast<const FBindableObject*>(LegacyHelper.GetRawPtr(ElementIndex));
			ObjectInner->SetObjectPropertyValue(ValueHelper.GetRawPtr(ElementIndex), LegacyElement.GetConstantValue());
			NumDroppedBindings += LegacyElement.HasBinding() ? 1 : 0;
		}

		if (NumDroppedBindings > 0)
		{
			UE_LOGF(LogAnimation, Warning,
				"FBindableContainer: property '%ls' migrated %d legacy element(s) but dropped %d per-element binding(s); bind the whole container instead.",
				*Tag.Name.ToString(), LegacyHelper.Num(), NumDroppedBindings);
		}
		return true;
	}

	// Plain TArray<Elem> with a matching element layout: replay the payload straight into the constant
	if (UE::UAF::Private::IsLegacyArrayInnerCompatible(Tag, ValueArrayProperty->Inner))
	{
		ValueArrayProperty->SerializeItem(Slot, GetMutableConstantValueMemory(), nullptr);
		return true;
	}

	return false;
}

bool FBindableObject::SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot)
{
	if (Tag.Type == NAME_ObjectProperty)
	{
		UObject* OldValue = nullptr;
		Slot << OldValue;
		ConstantValue = OldValue;

		ObjectClass = UE::UAF::Private::ResolveTypeFromPropertyTag<UClass>(Tag);
		if (!ObjectClass && OldValue)
		{
			ObjectClass = OldValue->GetClass();
		}
		
		if (!ObjectClass)
		{
			UE_LOGF(LogAnimation, Error,
				"FBindableObject::SerializeFromMismatchedTag: could not resolve object class '%ls' for property '%ls'",
				*WriteToString<64>(Tag.GetType().GetParameterName(0)), *Tag.Name.ToString());
		}
		
		return true;
	}
	
	return false;
}

#undef IMPLEMENT_BINDABLE_POD_SERIALIZE_FROM_MISMATCHED_TAG
#endif // WITH_SERIALIZE_FROM_MISMATCHED_TAG
