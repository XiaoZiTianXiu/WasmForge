// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"
#include "Param/ParamType.h"
#include "StructUtils/PropertyBag.h"
#include "UAFTestVars.h"
#include "UObject/EnumProperty.h"
#include "UObject/SoftObjectPtr.h"
#include "Variables/UAFVariableTypeConversion.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{

struct FVariableTypeConversionTestFixture
{
	FInstancedPropertyBag Bag;

	FVariableTypeConversionTestFixture()
	{
		Bag.AddProperties({
			FPropertyBagPropertyDesc("FloatVar", EPropertyBagPropertyType::Float),
			FPropertyBagPropertyDesc("DoubleVar", EPropertyBagPropertyType::Double),
			FPropertyBagPropertyDesc("Int32Var", EPropertyBagPropertyType::Int32),
			FPropertyBagPropertyDesc("Int64Var", EPropertyBagPropertyType::Int64),
			FPropertyBagPropertyDesc("ByteVar", EPropertyBagPropertyType::Byte),
			FPropertyBagPropertyDesc("BoolVar", EPropertyBagPropertyType::Bool),
			FPropertyBagPropertyDesc("EnumVar", EPropertyBagPropertyType::Enum, StaticEnum<EUAFTestEnum>()),
			FPropertyBagPropertyDesc("VectorVar", EPropertyBagPropertyType::Struct, TBaseStructure<FVector>::Get()),
			FPropertyBagPropertyDesc("NameVar", EPropertyBagPropertyType::Name),
			FPropertyBagPropertyDesc("ObjectVar", EPropertyBagPropertyType::Object, UObject::StaticClass()),
			FPropertyBagPropertyDesc("StructObjectVar", EPropertyBagPropertyType::Object, UScriptStruct::StaticClass()),
			FPropertyBagPropertyDesc("ClassVar", EPropertyBagPropertyType::Class, UObject::StaticClass()),
			FPropertyBagPropertyDesc("DoubleArray", EPropertyBagContainerType::Array, EPropertyBagPropertyType::Double),
			FPropertyBagPropertyDesc("SoftObjectVar", EPropertyBagPropertyType::SoftObject, UObject::StaticClass()),
			FPropertyBagPropertyDesc("SoftStructVar", EPropertyBagPropertyType::SoftObject, UScriptStruct::StaticClass()),
			FPropertyBagPropertyDesc("WideEnumVar", EPropertyBagPropertyType::Enum, StaticEnum<EUAFTestWideEnum>()),
			FPropertyBagPropertyDesc("UnsignedEnumVar", EPropertyBagPropertyType::Enum, StaticEnum<EUAFTestUnsignedEnum>()),
		});
	}

	template<typename T>
	EPropertyBagResult Write(FName InName, const FAnimNextParamType& InType, const T& InValue)
	{
		const FPropertyBagPropertyDesc* Desc = Bag.FindPropertyDescByName(InName);
		REQUIRE(Desc != nullptr);
		uint8* Memory = Desc->CachedProperty->ContainerPtrToValuePtr<uint8>(Bag.GetMutableValue().GetMemory());
		return Private::CopyVariableToProperty(InType, TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&InValue), sizeof(T)), Desc->CachedProperty, Memory);
	}

	template<typename T>
	EPropertyBagResult Write(FName InName, const T& InValue)
	{
		return Write(InName, FAnimNextParamType::GetType<T>(), InValue);
	}

	static FAnimNextParamType EnumType()
	{
		return FAnimNextParamType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, StaticEnum<EUAFTestEnum>());
	}

	static FAnimNextParamType ArrayType(EPropertyBagPropertyType InElementType)
	{
		return FAnimNextParamType(InElementType, EPropertyBagContainerType::Array);
	}
};

TEST_CASE("VariableTypeConversion::WidthChangingNumericWrites", "[UAF][unit][MustPass]")
{
	FVariableTypeConversionTestFixture Fixture;

	REQUIRE(Fixture.Write("DoubleVar", 1.5f) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueDouble("DoubleVar").GetValue() == 1.5);

	REQUIRE(Fixture.Write("FloatVar", 2.5) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueFloat("FloatVar").GetValue() == 2.5f);

	REQUIRE(Fixture.Write("Int64Var", static_cast<int32>(-7)) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueInt64("Int64Var").GetValue() == -7);

	REQUIRE(Fixture.Write("Int32Var", static_cast<uint8>(200)) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueInt32("Int32Var").GetValue() == 200);

	REQUIRE(Fixture.Write("Int32Var", static_cast<int64>(123456)) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueInt32("Int32Var").GetValue() == 123456);

	REQUIRE(Fixture.Write("DoubleVar", static_cast<int32>(42)) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueDouble("DoubleVar").GetValue() == 42.0);
}

TEST_CASE("VariableTypeConversion::FloatToIntegerTruncatesLikeReads", "[UAF][unit][MustPass]")
{
	FVariableTypeConversionTestFixture Fixture;

	REQUIRE(Fixture.Write("Int32Var", 3.75f) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueInt32("Int32Var").GetValue() == 3);

	REQUIRE(Fixture.Write("BoolVar", 1.5f) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueBool("BoolVar").GetValue() == true);

	REQUIRE(Fixture.Write("BoolVar", 0.25f) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueBool("BoolVar").GetValue() == false);
}

TEST_CASE("VariableTypeConversion::EnumAndByteWrites", "[UAF][unit][MustPass]")
{
	FVariableTypeConversionTestFixture Fixture;

	REQUIRE(Fixture.Write("EnumVar", static_cast<uint8>(2)) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueEnum<EUAFTestEnum>("EnumVar").GetValue() == EUAFTestEnum::ValueC);

	CHECK(Fixture.Write("EnumVar", static_cast<int32>(1)) == EPropertyBagResult::TypeMismatch);
	CHECK(Fixture.Bag.GetValueEnum<EUAFTestEnum>("EnumVar").GetValue() == EUAFTestEnum::ValueC);

	const uint8 EnumValue = static_cast<uint8>(EUAFTestEnum::ValueB);
	REQUIRE(Fixture.Write("ByteVar", FVariableTypeConversionTestFixture::EnumType(), EnumValue) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueByte("ByteVar").GetValue() == 1);
}

TEST_CASE("VariableTypeConversion::EnumWritesFillWideUnderlyingTypes", "[UAF][unit][MustPass]")
{
	const FEnumProperty* EnumProperty = CastField<FEnumProperty>(FUAFWideEnumStruct::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FUAFWideEnumStruct, EnumVal)));
	REQUIRE(EnumProperty != nullptr);
	REQUIRE(EnumProperty->GetElementSize() == sizeof(int32));

	FUAFWideEnumStruct Target;
	Target.Before = 0x11;
	Target.After = 0x22;
	uint8* Memory = EnumProperty->ContainerPtrToValuePtr<uint8>(&Target);

	// Only the first byte is the value; the rest must not be read
	const uint8 Source[4] = { static_cast<uint8>(EUAFTestWideEnum::Small), 0xAA, 0xAA, 0xAA };
	const FAnimNextParamType WideEnumType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, StaticEnum<EUAFTestWideEnum>());
	REQUIRE(Private::CopyVariableToProperty(WideEnumType, TConstArrayView<uint8>(Source, 1), EnumProperty, Memory) == EPropertyBagResult::Success);
	CHECK(Target.EnumVal == EUAFTestWideEnum::Small);
	CHECK(Target.Before == 0x11);
	CHECK(Target.After == 0x22);

	Target.EnumVal = EUAFTestWideEnum::Large;
	const uint8 ByteValue = static_cast<uint8>(EUAFTestWideEnum::Small);
	REQUIRE(Private::CopyVariableToProperty(FAnimNextParamType::GetType<uint8>(), TConstArrayView<uint8>(&ByteValue, 1), EnumProperty, Memory) == EPropertyBagResult::Success);
	CHECK(Target.EnumVal == EUAFTestWideEnum::Small);
}

TEST_CASE("VariableTypeConversion::EnumWritesAcceptNativeEnumWidths", "[UAF][unit][MustPass]")
{
	const FEnumProperty* EnumProperty = CastField<FEnumProperty>(FUAFWideEnumStruct::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FUAFWideEnumStruct, EnumVal)));
	REQUIRE(EnumProperty != nullptr);
	const FAnimNextParamType WideEnumType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, StaticEnum<EUAFTestWideEnum>());

	// Typed callers pass sizeof(T), which is four bytes for an int32 enum
	FUAFWideEnumStruct Target;
	Target.EnumVal = EUAFTestWideEnum::Small;
	const EUAFTestWideEnum Large = EUAFTestWideEnum::Large;
	REQUIRE(Private::CopyVariableToProperty(WideEnumType, TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&Large), sizeof(Large)), EnumProperty, EnumProperty->ContainerPtrToValuePtr<uint8>(&Target)) == EPropertyBagResult::Success);
	CHECK(Target.EnumVal == EUAFTestWideEnum::Large);

	// Enum variables store the enum's underlying type, so the whole value lands
	FVariableTypeConversionTestFixture Fixture;
	REQUIRE(Fixture.Write("WideEnumVar", WideEnumType, EUAFTestWideEnum::Large) == EPropertyBagResult::Success);
	const FPropertyBagPropertyDesc* Desc = Fixture.Bag.FindPropertyDescByName("WideEnumVar");
	REQUIRE(Desc != nullptr);
	const FEnumProperty* VariableProperty = CastField<FEnumProperty>(Desc->CachedProperty);
	REQUIRE(VariableProperty != nullptr);
	CHECK(VariableProperty->GetUnderlyingProperty()->GetSignedIntPropertyValue(VariableProperty->ContainerPtrToValuePtr<void>(Fixture.Bag.GetValue().GetMemory())) == static_cast<int64>(EUAFTestWideEnum::Large));

	// An unsigned enum value above the signed range still fits its storage
	const FAnimNextParamType UnsignedEnumType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, StaticEnum<EUAFTestUnsignedEnum>());
	REQUIRE(Fixture.Write("UnsignedEnumVar", UnsignedEnumType, EUAFTestUnsignedEnum::Large) == EPropertyBagResult::Success);
	const FEnumProperty* UnsignedProperty = CastField<FEnumProperty>(Fixture.Bag.FindPropertyDescByName("UnsignedEnumVar")->CachedProperty);
	REQUIRE(UnsignedProperty != nullptr);
	CHECK(UnsignedProperty->GetUnderlyingProperty()->GetUnsignedIntPropertyValue(UnsignedProperty->ContainerPtrToValuePtr<void>(Fixture.Bag.GetValue().GetMemory())) == static_cast<uint64>(EUAFTestUnsignedEnum::Large));
}

TEST_CASE("VariableTypeConversion::SoftPointerWritesKeepSoftStorage", "[UAF][unit][MustPass]")
{
	FVariableTypeConversionTestFixture Fixture;
	UObject* Target = UObject::StaticClass();

	// A soft pointer to a narrower class upcasts into a broader soft variable
	const FAnimNextParamType SoftClassObjectType(EPropertyBagPropertyType::SoftObject, EPropertyBagContainerType::None, UClass::StaticClass());
	REQUIRE(Fixture.Write("SoftObjectVar", SoftClassObjectType, TSoftObjectPtr<UObject>(Target)) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueSoftPath("SoftObjectVar").GetValue() == FSoftObjectPath(Target));

	// A soft pointer to a broader class does not narrow, and the destination keeps its value
	CHECK(Fixture.Write("SoftStructVar", TSoftObjectPtr<UObject>(Target)) == EPropertyBagResult::TypeMismatch);
	CHECK(Fixture.Bag.GetValueSoftPath("SoftStructVar").GetValue().IsNull());
}

TEST_CASE("VariableTypeConversion::FailedWritesLeaveDestinationUntouched", "[UAF][unit][MustPass]")
{
	FVariableTypeConversionTestFixture Fixture;

	REQUIRE(Fixture.Write("FloatVar", 4.0f) == EPropertyBagResult::Success);
	CHECK(Fixture.Write("FloatVar", FName("NotANumber")) == EPropertyBagResult::TypeMismatch);
	CHECK(Fixture.Bag.GetValueFloat("FloatVar").GetValue() == 4.0f);

	CHECK(Fixture.Write("NameVar", FString(TEXT("Text"))) == EPropertyBagResult::TypeMismatch);
	CHECK(Fixture.Bag.GetValueName("NameVar").GetValue() == NAME_None);

	REQUIRE(Fixture.Write("VectorVar", FVector(1.0, 2.0, 3.0)) == EPropertyBagResult::Success);
	CHECK(Fixture.Write("VectorVar", FQuat::Identity) == EPropertyBagResult::TypeMismatch);
	CHECK((*Fixture.Bag.GetValueStruct<FVector>("VectorVar").GetValue() == FVector(1.0, 2.0, 3.0)));

	// A value whose size disagrees with its declared type is rejected before any write
	const FPropertyBagPropertyDesc* Desc = Fixture.Bag.FindPropertyDescByName("FloatVar");
	uint8* Memory = Desc->CachedProperty->ContainerPtrToValuePtr<uint8>(Fixture.Bag.GetMutableValue().GetMemory());
	const double Wide = 9.0;
	CHECK(Private::CopyVariableToProperty(FAnimNextParamType::GetType<float>(), TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&Wide), sizeof(Wide)), Desc->CachedProperty, Memory) == EPropertyBagResult::TypeMismatch);
	CHECK(Fixture.Bag.GetValueFloat("FloatVar").GetValue() == 4.0f);
}

TEST_CASE("VariableTypeConversion::SoftPointerWritesResolveToHardPointers", "[UAF][unit][MustPass]")
{
	FVariableTypeConversionTestFixture Fixture;
	UObject* Target = UObject::StaticClass();

	const TSoftObjectPtr<UObject> SoftObject(Target);
	REQUIRE(Fixture.Write("ObjectVar", SoftObject) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueObject("ObjectVar").GetValue() == Target);

	const TSoftClassPtr<UObject> SoftClass(Target);
	REQUIRE(Fixture.Write("ClassVar", SoftClass) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueClass("ClassVar").GetValue() == Target);

	// A soft pointer to the wrong class is rejected, and the destination keeps its value
	CHECK(Fixture.Write("StructObjectVar", SoftObject) == EPropertyBagResult::TypeMismatch);
	CHECK(Fixture.Bag.GetValueObject("StructObjectVar").GetValue() == nullptr);

	// An unloaded soft pointer writes null, as a read of it would produce
	const TSoftClassPtr<UObject> UnloadedClass(FSoftObjectPath(TEXT("/Script/UAFTests.DoesNotExistClass")));
	REQUIRE(Fixture.Write("ClassVar", UnloadedClass) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueClass("ClassVar").GetValue() == nullptr);

	const TSoftObjectPtr<UObject> Unloaded(FSoftObjectPath(TEXT("/Script/UAFTests.DoesNotExist")));
	REQUIRE(Fixture.Write("ObjectVar", Unloaded) == EPropertyBagResult::Success);
	CHECK(Fixture.Bag.GetValueObject("ObjectVar").GetValue() == nullptr);
}

TEST_CASE("VariableTypeConversion::ArrayWritesConvertPerElementOrNotAtAll", "[UAF][unit][MustPass]")
{
	FVariableTypeConversionTestFixture Fixture;

	const TArray<float> Floats = { 1.0f, 2.0f, 3.0f };
	REQUIRE(Fixture.Write("DoubleArray", FVariableTypeConversionTestFixture::ArrayType(EPropertyBagPropertyType::Float), Floats) == EPropertyBagResult::Success);
	{
		const FPropertyBagArrayRef Doubles = Fixture.Bag.GetArrayRef("DoubleArray").GetValue();
		REQUIRE(Doubles.Num() == 3);
		CHECK(Doubles.GetValueDouble(0).GetValue() == 1.0);
		CHECK(Doubles.GetValueDouble(1).GetValue() == 2.0);
		CHECK(Doubles.GetValueDouble(2).GetValue() == 3.0);
	}

	const TArray<FName> Names = { FName("A"), FName("B") };
	CHECK(Fixture.Write("DoubleArray", FVariableTypeConversionTestFixture::ArrayType(EPropertyBagPropertyType::Name), Names) == EPropertyBagResult::TypeMismatch);
	{
		const FPropertyBagArrayRef Doubles = Fixture.Bag.GetArrayRef("DoubleArray").GetValue();
		REQUIRE(Doubles.Num() == 3);
		CHECK(Doubles.GetValueDouble(2).GetValue() == 3.0);
	}

	const TArray<int32> Integers = { 5 };
	CHECK(Fixture.Write("FloatVar", FVariableTypeConversionTestFixture::ArrayType(EPropertyBagPropertyType::Int32), Integers) == EPropertyBagResult::TypeMismatch);
}

} // namespace UE::UAF::Tests
