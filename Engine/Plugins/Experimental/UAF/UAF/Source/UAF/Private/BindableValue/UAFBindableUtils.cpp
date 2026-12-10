// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BindableValue/UAFBindableUtils.h"

#include "BindableValue/UAFBindableTypes.h"
#include "Containers/Map.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UnrealType.h"

namespace UE::UAF::BindableValue
{

namespace Private
{

template<typename BindableType, typename ValueType>
static void EvaluateValue(const FBindableValueBase& InBindable, FUAFAssetInstance* InContext, TNonNullPtr<const FProperty> InTargetProperty, void* OutTargetMemory)
{
	*static_cast<ValueType*>(OutTargetMemory) = static_cast<const BindableType&>(InBindable).GetValue(InContext);
}

static void EvaluateBool(const FBindableValueBase& InBindable, FUAFAssetInstance* InContext, TNonNullPtr<const FProperty> InTargetProperty, void* OutTargetMemory)
{
	// A bitfield bool shares its byte with other bits, so only FBoolProperty can write it.
	CastFieldChecked<FBoolProperty>(InTargetProperty.Get())->SetPropertyValue(OutTargetMemory, static_cast<const FBindableBool&>(InBindable).GetValue(InContext));
}

static void EvaluateEnum(const FBindableValueBase& InBindable, FUAFAssetInstance* InContext, TNonNullPtr<const FProperty> InTargetProperty, void* OutTargetMemory)
{
	const int32 Value = static_cast<const FBindableEnum&>(InBindable).GetValue(InContext);

	// The bindable stores an int32, but enum properties often declare a narrower underlying type (commonly uint8).
	// Write at the target's native underlying width.
	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(InTargetProperty.Get()))
	{
		EnumProperty->GetUnderlyingProperty()->SetIntPropertyValue(OutTargetMemory, static_cast<int64>(Value));
	}
	else if (const FByteProperty* ByteProperty = CastField<FByteProperty>(InTargetProperty.Get()))
	{
		ByteProperty->SetIntPropertyValue(OutTargetMemory, static_cast<uint64>(Value));
	}
}

static void EvaluateStruct(const FBindableValueBase& InBindable, FUAFAssetInstance* InContext, TNonNullPtr<const FProperty> InTargetProperty, void* OutTargetMemory)
{
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(InTargetProperty.Get()))
	{
		static_cast<const FBindableStruct&>(InBindable).GetValueToMem(InContext, StructProperty->Struct, static_cast<uint8*>(OutTargetMemory));
	}
}

static void EvaluateObject(const FBindableValueBase& InBindable, FUAFAssetInstance* InContext, TNonNullPtr<const FProperty> InTargetProperty, void* OutTargetMemory)
{
	if (const FObjectProperty* ObjectProperty = CastField<FObjectProperty>(InTargetProperty.Get()))
	{
		ObjectProperty->SetObjectPropertyValue(OutTargetMemory, static_cast<const FBindableObject&>(InBindable).GetValue(InContext));
	}
}

static void EvaluateContainer(const FBindableValueBase& InBindable, FUAFAssetInstance* InContext, TNonNullPtr<const FProperty> InTargetProperty, void* OutTargetMemory)
{
	// GetValueToMem writes the declared type, so the target must be able to hold it.
	const FBindableContainer& Container = static_cast<const FBindableContainer&>(InBindable);
	if (Container.IsReadCompatibleType(FAnimNextParamType::FromProperty(InTargetProperty.Get())))
	{
		Container.GetValueToMem(InContext, static_cast<uint8*>(OutTargetMemory));
	}
}

static TMap<const UScriptStruct*, FEvaluateBindableFn> BuildEvaluatorMap()
{
	TMap<const UScriptStruct*, FEvaluateBindableFn> Map;
	Map.Add(FBindableBool::StaticStruct(), &EvaluateBool);
	Map.Add(FBindableFloat::StaticStruct(), &EvaluateValue<FBindableFloat, float>);
	Map.Add(FBindableDouble::StaticStruct(), &EvaluateValue<FBindableDouble, double>);
	Map.Add(FBindableInt32::StaticStruct(), &EvaluateValue<FBindableInt32, int32>);
	Map.Add(FBindableInt64::StaticStruct(), &EvaluateValue<FBindableInt64, int64>);
	Map.Add(FBindableByte::StaticStruct(), &EvaluateValue<FBindableByte, uint8>);
	Map.Add(FBindableName::StaticStruct(), &EvaluateValue<FBindableName, FName>);
	Map.Add(FBindableVector::StaticStruct(), &EvaluateValue<FBindableVector, FVector>);
	Map.Add(FBindableQuat::StaticStruct(), &EvaluateValue<FBindableQuat, FQuat>);
	Map.Add(FBindableTransform::StaticStruct(), &EvaluateValue<FBindableTransform, FTransform>);
	Map.Add(FBindableEnum::StaticStruct(), &EvaluateEnum);
	Map.Add(FBindableStruct::StaticStruct(), &EvaluateStruct);
	Map.Add(FBindableObject::StaticStruct(), &EvaluateObject);
	Map.Add(FBindableContainer::StaticStruct(), &EvaluateContainer);
	return Map;
}

} // namespace Private

#if WITH_EDITORONLY_DATA
const UScriptStruct* FindBindableStructForType(const FAnimNextParamType& InType)
{
	// The FBindableObject picker can't filter classes.
	// GetBindableStructForType already rejects scalar classes, but it maps every array to FBindableContainer.
	const FAnimNextParamType::EValueType ValueType = InType.GetValueType();
	if (InType.GetContainerType() == FAnimNextParamType::EContainerType::Array
		&& (ValueType == FAnimNextParamType::EValueType::Class || ValueType == FAnimNextParamType::EValueType::SoftClass))
	{
		return nullptr;
	}

	// FBindableEnum stores an int32.
	// Only an enum class keeps its declared underlying type in a property.
	// Other enums are stored as bytes.
	if (ValueType == FAnimNextParamType::EValueType::Enum)
	{
		const UEnum* Enum = Cast<UEnum>(InType.GetValueTypeObject());
		if (Enum != nullptr && Enum->GetCppForm() == UEnum::ECppForm::EnumClass
			&& (Enum->GetUnderlyingType() == UEnum::EUnderlyingType::int64 || Enum->GetUnderlyingType() == UEnum::EUnderlyingType::uint64))
		{
			return nullptr;
		}
	}

	return FBindableValueBase::GetBindableStructForType(InType);
}

const UScriptStruct* FindBindableStructForProperty(TNonNullPtr<const FProperty> InProperty)
{
	// The property's own underlying type is exact, even where it differs from the type its enum declares.
	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(InProperty.Get()))
	{
		if (EnumProperty->GetUnderlyingProperty()->GetElementSize() > sizeof(int32))
		{
			return nullptr;
		}
	}

	return FindBindableStructForType(FAnimNextParamType::FromProperty(InProperty.Get()));
}

bool ConfigureBindableForType(FBindableValueBase& InOutBindable, const UScriptStruct* InBindableStruct, const FAnimNextParamType& InType)
{
	UObject* ValueTypeObject = const_cast<UObject*>(InType.GetValueTypeObject());

	if (InBindableStruct == FBindableEnum::StaticStruct())
	{
		return static_cast<FBindableEnum&>(InOutBindable).SetEnumClass(Cast<UEnum>(ValueTypeObject));
	}

	if (InBindableStruct == FBindableStruct::StaticStruct())
	{
		return static_cast<FBindableStruct&>(InOutBindable).SetStructClass(Cast<UScriptStruct>(ValueTypeObject));
	}

	if (InBindableStruct == FBindableObject::StaticStruct())
	{
		return static_cast<FBindableObject&>(InOutBindable).SetObjectClass(Cast<UClass>(ValueTypeObject));
	}

	if (InBindableStruct == FBindableContainer::StaticStruct())
	{
		// Property bags default-construct containers untyped.
		return static_cast<FBindableContainer&>(InOutBindable).SetDeclaredType(InType);
	}

	return false;
}
#endif // WITH_EDITORONLY_DATA

FEvaluateBindableFn FindBindableEvaluator(const UScriptStruct* InBindableStruct)
{
	// Function-local static initialization is thread safe, so the map is built once.
	static const TMap<const UScriptStruct*, FEvaluateBindableFn> EvaluatorMap = Private::BuildEvaluatorMap();

	const FEvaluateBindableFn* Evaluator = EvaluatorMap.Find(InBindableStruct);
	return Evaluator != nullptr ? *Evaluator : nullptr;
}

bool EvaluateBindableToMemory(const FBindableValueBase& InBindable, const UScriptStruct* InBindableStruct, FUAFAssetInstance* InContext, TNonNullPtr<const FProperty> InTargetProperty, void* OutTargetMemory)
{
	const FEvaluateBindableFn Evaluator = FindBindableEvaluator(InBindableStruct);
	if (Evaluator == nullptr)
	{
		return false;
	}

	Evaluator(InBindable, InContext, InTargetProperty, OutTargetMemory);
	return true;
}

#if WITH_EDITOR
void SetBindableConstantFromMemory(FBindableValueBase& InOutBindable, TNonNullPtr<const UScriptStruct> InBindableStruct, TNonNullPtr<const FProperty> InSourceProperty,
	TNonNullPtr<const uint8> InSourceMemory)
{
	const UScriptStruct* BindableStruct = InBindableStruct;
	const FProperty* SourceProperty = InSourceProperty;
	const uint8* SourceMemory = InSourceMemory;

	if (BindableStruct == FBindableEnum::StaticStruct())
	{
		int64 Value = 0;
		if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(SourceProperty))
		{
			Value = EnumProperty->GetUnderlyingProperty()->GetSignedIntPropertyValue(SourceMemory);
		}
		else if (const FByteProperty* ByteProperty = CastField<FByteProperty>(SourceProperty))
		{
			Value = ByteProperty->GetSignedIntPropertyValue(SourceMemory);
		}
		static_cast<FBindableEnum&>(InOutBindable).SetConstantValue(static_cast<int32>(Value));
		return;
	}

	if (BindableStruct == FBindableStruct::StaticStruct())
	{
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(SourceProperty))
		{
			FInstancedStruct Value;
			Value.InitializeAs(StructProperty->Struct, SourceMemory);
			static_cast<FBindableStruct&>(InOutBindable).SetConstantValue(MoveTemp(Value));
		}
		return;
	}

	if (BindableStruct == FBindableObject::StaticStruct())
	{
		if (const FObjectProperty* ObjectProperty = CastField<FObjectProperty>(SourceProperty))
		{
			static_cast<FBindableObject&>(InOutBindable).SetConstantValue(ObjectProperty->GetObjectPropertyValue(SourceMemory));
		}
		return;
	}

	if (BindableStruct == FBindableContainer::StaticStruct())
	{
		// The constant lives in a bag, not in a ConstantValue property of the bindable.
		FBindableContainer& Container = static_cast<FBindableContainer&>(InOutBindable);
		const FProperty* ValueProperty = Container.GetValueProperty();
		if (ValueProperty != nullptr && ValueProperty->SameType(SourceProperty))
		{
			ValueProperty->CopyCompleteValue(Container.GetMutableConstantValueMemory(), SourceMemory);
		}
		return;
	}

	// A bitfield bool source shares its byte with other bits, so only FBoolProperty can read it.
	if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(SourceProperty))
	{
		if (BindableStruct == FBindableBool::StaticStruct())
		{
			static_cast<FBindableBool&>(InOutBindable).SetConstantValue(BoolProperty->GetPropertyValue(SourceMemory));
		}
		return;
	}

	// The remaining bindables hold a ConstantValue of exactly the source's type.
	if (const FProperty* ConstantProperty = UE::UAF::Private::FindSimpleValueProperty(BindableStruct))
	{
		if (ConstantProperty->SameType(SourceProperty))
		{
			ConstantProperty->CopyCompleteValue(ConstantProperty->ContainerPtrToValuePtr<void>(&InOutBindable), SourceMemory);
		}
	}
}
#endif

} // namespace UE::UAF::BindableValue
