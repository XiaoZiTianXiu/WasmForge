// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugValue.h"

#include "Components/ActorComponent.h"
#include "Components/SceneComponent.h"
#include "Dom/JsonValue.h"
#include "GameFramework/Actor.h"
#include "Hash/CityHash.h"
#include "UObject/EnumProperty.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"

namespace UE::LiveDebugView
{

FString TruncateForDisplay(FString Text)
{
	if (Text.Len() > MaxDisplayStringLength)
	{
		Text.LeftInline(MaxDisplayStringLength);
		Text += TEXT("...");
	}
	return Text;
}

namespace Private
{
	/** Integers beyond this can't all be held exactly by a double. */
	constexpr int64 MaxExactDoubleInteger = 1ll << 53;

	/** Below this, a double rounds to int64 safely on every RoundToInt64 implementation. */
	constexpr double MaxSafeRoundToInt64 = 4.0e18;

	/** Containers hash at most this many elements, and display as their count past it, to bound the work per value. */
	constexpr int32 MaxExportedElements = 64;

	/** Longer number formats are ignored, so their literal text isn't repeated into every cell. */
	constexpr int32 MaxNumberFormatLength = 64;

	uint64 HashCount(int32 Num)
	{
		return CityHash64(&Num, sizeof(Num));
	}

	uint64 HashElementContent(const FProperty* Property, const void* ElementValue)
	{
		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
		{
			FScriptArrayHelper ArrayHelper(ArrayProperty, ElementValue);
			const int32 Num = ArrayHelper.Num();
			uint64 Hash = HashCount(Num);
			if (Num > 0 && ArrayProperty->Inner->HasAnyPropertyFlags(CPF_IsPlainOldData))
			{
				return CityHash64WithSeed(ArrayHelper.GetRawPtr(0), static_cast<SIZE_T>(Num) * ArrayProperty->Inner->GetElementSize(), Hash);
			}
			for (int32 Index = 0; Index < FMath::Min(Num, MaxExportedElements); ++Index)
			{
				const uint64 ElementHash = HashElementContent(ArrayProperty->Inner, ArrayHelper.GetRawPtr(Index));
				Hash = CityHash64WithSeed(&ElementHash, sizeof(ElementHash), Hash);
			}
			return Hash;
		}
		if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
		{
			FScriptMapHelper MapHelper(MapProperty, ElementValue);
			uint64 Hash = HashCount(MapHelper.Num());
			int32 Hashed = 0;
			for (FScriptMapHelper::FIterator It(MapHelper); It && Hashed < MaxExportedElements; ++It, ++Hashed)
			{
				const uint64 PairHash[] = { HashElementContent(MapProperty->KeyProp, MapHelper.GetKeyPtr(It)), HashElementContent(MapProperty->ValueProp, MapHelper.GetValuePtr(It)) };
				Hash = CityHash64WithSeed(PairHash, sizeof(PairHash), Hash);
			}
			return Hash;
		}
		if (const FSetProperty* SetProperty = CastField<FSetProperty>(Property))
		{
			FScriptSetHelper SetHelper(SetProperty, ElementValue);
			uint64 Hash = HashCount(SetHelper.Num());
			int32 Hashed = 0;
			for (FScriptSetHelper::FIterator It(SetHelper); It && Hashed < MaxExportedElements; ++It, ++Hashed)
			{
				const uint64 ElementHash = HashElementContent(SetProperty->ElementProp, SetHelper.GetElementPtr(It));
				Hash = CityHash64WithSeed(&ElementHash, sizeof(ElementHash), Hash);
			}
			return Hash;
		}
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property); StructProperty && StructProperty->Struct == nullptr)
		{
			return 0;
		}

		FString Text;
		Property->ExportTextItem_Direct(Text, ElementValue, nullptr, nullptr, PPF_IncludeTransient);
		uint64 Hash = CityHash64(*Text, Text.Len() * sizeof(TCHAR));
		// Export text can drop detail (FDateTime's has no fractional seconds), which the type hash, where there is one, keeps.
		if (Property->HasAnyPropertyFlags(CPF_HasGetValueTypeHash))
		{
			const uint32 TypeHash = Property->GetValueTypeHash(ElementValue);
			Hash = CityHash64WithSeed(&TypeHash, sizeof(TypeHash), Hash);
		}
		return Hash;
	}

	FString ExportElementText(const FProperty* Property, const void* ElementValue)
	{
		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
		{
			FScriptArrayHelper ArrayHelper(ArrayProperty, ElementValue);
			return FString::Printf(TEXT("[%d items]"), ArrayHelper.Num());
		}
		if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
		{
			const int32 Num = FScriptMapHelper(MapProperty, ElementValue).Num();
			if (Num > MaxExportedElements)
			{
				return FString::Printf(TEXT("[%d items]"), Num);
			}
		}
		if (const FSetProperty* SetProperty = CastField<FSetProperty>(Property))
		{
			const int32 Num = FScriptSetHelper(SetProperty, ElementValue).Num();
			if (Num > MaxExportedElements)
			{
				return FString::Printf(TEXT("[%d items]"), Num);
			}
		}

		// The Item variant always writes, so values equal to their default (e.g. empty maps) still show as "()".
		FString Text;
		Property->ExportTextItem_Direct(Text, ElementValue, nullptr, nullptr, PPF_IncludeTransient);
		return Text;
	}

	FString ExportPropertyRefText(const FPropertyRef& Ref)
	{
		if (!Ref.bStaticArray)
		{
			return TruncateForDisplay(ExportElementText(Ref.Property, Ref.Value));
		}

		TArray<FString> Elements;
		for (int32 Index = 0; Index < Ref.GetStaticArrayNum(); ++Index)
		{
			Elements.Add(FValue::FromElement(Ref.Property, Ref.GetStaticArrayElement(Index), /*bDetach*/ true).ToDisplayString());
		}
		return TruncateForDisplay(TEXT("[") + FString::Join(Elements, TEXT(", ")) + TEXT("]"));
	}

	/** Named values and flag combinations ("A | B") by name; anything else as its number. */
	FString EnumValueName(const UEnum* Enum, int64 Value)
	{
		if (Enum == nullptr || !Enum->IsValidEnumValueOrBitfield(Value))
		{
			return LexToString(Value);
		}
		FString Name = Enum->GetValueOrBitfieldAsString(Value);
		return Name.IsEmpty() ? LexToString(Value) : Name;
	}

	FString NonFiniteName(double Number)
	{
		return FMath::IsNaN(Number) ? TEXT("NaN") : (Number > 0.0 ? TEXT("inf") : TEXT("-inf"));
	}

	/** "%%" is a literal percent sign in the text around a number's conversion. */
	FString UnescapePercents(const FString& Literal)
	{
		return Literal.Replace(TEXT("%%"), TEXT("%"), ESearchCase::CaseSensitive);
	}

	/**
	 * Formats a number with the one f, d or i conversion in a user-supplied printf-style format, by hand so any format
	 * text is safe. Returns false when the format has no usable conversion.
	 */
	bool FormatNumber(double Number, const FString& Format, FString& OutText)
	{
		if (Format.Len() > MaxNumberFormatLength)
		{
			return false;
		}

		int32 PercentIndex = INDEX_NONE;
		for (int32 Index = 0; Index < Format.Len(); ++Index)
		{
			if (Format[Index] != TEXT('%'))
			{
				continue;
			}
			if (Index + 1 < Format.Len() && Format[Index + 1] == TEXT('%'))
			{
				++Index;
				continue;
			}
			PercentIndex = Index;
			break;
		}
		if (PercentIndex == INDEX_NONE)
		{
			return false;
		}

		int32 Cursor = PercentIndex + 1;
		bool bPlus = false;
		bool bSpace = false;
		bool bZeroPad = false;
		bool bLeftAlign = false;
		for (; Cursor < Format.Len(); ++Cursor)
		{
			const TCHAR Flag = Format[Cursor];
			if (Flag == TEXT('+')) { bPlus = true; }
			else if (Flag == TEXT(' ')) { bSpace = true; }
			else if (Flag == TEXT('0')) { bZeroPad = true; }
			else if (Flag == TEXT('-')) { bLeftAlign = true; }
			else { break; }
		}

		int32 Width = 0;
		for (; Cursor < Format.Len() && FChar::IsDigit(Format[Cursor]); ++Cursor)
		{
			Width = FMath::Min(Width * 10 + (Format[Cursor] - TEXT('0')), 40);
		}

		int32 Precision = INDEX_NONE;
		if (Cursor < Format.Len() && Format[Cursor] == TEXT('.'))
		{
			Precision = 0;
			for (++Cursor; Cursor < Format.Len() && FChar::IsDigit(Format[Cursor]); ++Cursor)
			{
				Precision = FMath::Min(Precision * 10 + (Format[Cursor] - TEXT('0')), 6);
			}
		}

		if (Cursor >= Format.Len())
		{
			return false;
		}
		const TCHAR Conversion = Format[Cursor];

		FString Body;
		if (!FMath::IsFinite(Number))
		{
			Body = NonFiniteName(FMath::Abs(Number));
		}
		else if (Conversion == TEXT('f'))
		{
			Body = FString::Printf(TEXT("%.*f"), Precision == INDEX_NONE ? 2 : Precision, FMath::Abs(Number));
		}
		else if (Conversion == TEXT('d') || Conversion == TEXT('i'))
		{
			// Rounds the magnitude, so there's no Abs(INT64_MIN); past the safe int64 range prints the double's digits.
			const double Magnitude = FMath::Abs(Number);
			Body = Magnitude < MaxSafeRoundToInt64 ? LexToString(FMath::RoundToInt64(Magnitude)) : FString::Printf(TEXT("%.0f"), Magnitude);
			if (Precision != INDEX_NONE && Body.Len() < Precision)
			{
				Body = FString::ChrN(Precision - Body.Len(), TEXT('0')) + Body;
			}
		}
		else
		{
			return false;
		}

		// No "-0.0": a negative number only gets its sign when the digits shown aren't all zero.
		const bool bNegative = Number < 0.0 && (!FMath::IsFinite(Number) || Body.FindLastCharByPredicate([](TCHAR Char) { return Char >= TEXT('1') && Char <= TEXT('9'); }) != INDEX_NONE);
		const FString Sign = bNegative ? TEXT("-") : (bPlus ? TEXT("+") : (bSpace ? TEXT(" ") : TEXT("")));
		FString Formatted = Sign + Body;
		const int32 Padding = Width - Formatted.Len();
		if (Padding > 0)
		{
			Formatted = bLeftAlign ? Formatted + FString::ChrN(Padding, TEXT(' '))
				: bZeroPad && FMath::IsFinite(Number) ? Sign + FString::ChrN(Padding, TEXT('0')) + Body
				: FString::ChrN(Padding, TEXT(' ')) + Formatted;
		}

		OutText = UnescapePercents(Format.Left(PercentIndex)) + Formatted + UnescapePercents(Format.Mid(Cursor + 1));
		return true;
	}
}

int32 FPropertyRef::GetStaticArrayNum() const
{
	return bStaticArray && Property != nullptr ? Property->ArrayDim : 1;
}

const void* FPropertyRef::GetStaticArrayElement(int32 Index) const
{
	return static_cast<const uint8*>(Value) + static_cast<SIZE_T>(Index) * Property->GetElementSize();
}

uint64 FPropertyRef::HashContent() const
{
	if (Property == nullptr || Value == nullptr)
	{
		return 0;
	}
	uint64 Hash = Private::HashCount(GetStaticArrayNum());
	for (int32 Index = 0; Index < GetStaticArrayNum(); ++Index)
	{
		const uint64 ElementHash = Private::HashElementContent(Property, bStaticArray ? GetStaticArrayElement(Index) : Value);
		Hash = CityHash64WithSeed(&ElementHash, sizeof(ElementHash), Hash);
	}
	return Hash;
}

FValue FValue::MakeNull()
{
	return FValue();
}

FValue FValue::MakeBool(bool bInValue)
{
	FValue Value;
	Value.Storage.Set<bool>(bInValue);
	return Value;
}

FValue FValue::MakeNumber(double InValue)
{
	FValue Value;
	Value.Storage.Set<double>(InValue);
	return Value;
}

FValue FValue::MakeString(FString InValue)
{
	FValue Value;
	Value.Storage.Set<FString>(MoveTemp(InValue));
	return Value;
}

FValue FValue::MakeVector(const FVector& InValue)
{
	FValue Value;
	Value.Storage.Set<FVector>(InValue);
	return Value;
}

FValue FValue::MakeRotator(const FRotator& InValue)
{
	FValue Value;
	Value.Storage.Set<FRotator>(InValue);
	return Value;
}

FValue FValue::MakeObject(UObject* InObject)
{
	if (InObject == nullptr)
	{
		return MakeNull();
	}

	FValue Value;
	Value.Storage.Set<TWeakObjectPtr<UObject>>(InObject);
	return Value;
}

FValue FValue::MakePropertyRef(const FProperty* InProperty, const void* InPropertyValue, bool bInStaticArray)
{
	FValue Value;
	Value.Storage.Set<FPropertyRef>(FPropertyRef{ InProperty, InPropertyValue, bInStaticArray });
	return Value;
}

FValue FValue::MakeDetached(const FPropertyRef& Ref)
{
	FValue Value = MakeString(Private::ExportPropertyRefText(Ref));
	Value.ContentHash = Ref.HashContent();
	return Value;
}

FValue FValue::FromProperty(const FProperty* InProperty, const void* InPropertyValue, bool bDetach)
{
	if (InProperty == nullptr || InPropertyValue == nullptr)
	{
		return MakeNull();
	}
	if (InProperty->ArrayDim > 1)
	{
		const FValue StaticArray = MakePropertyRef(InProperty, InPropertyValue, /*bInStaticArray*/ true);
		return bDetach ? StaticArray.Detach() : StaticArray;
	}
	return FromElement(InProperty, InPropertyValue, bDetach);
}

FValue FValue::FromElement(const FProperty* InProperty, const void* InElementValue, bool bDetach)
{
	if (InProperty == nullptr || InElementValue == nullptr)
	{
		return MakeNull();
	}

	if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(InProperty))
	{
		return MakeBool(BoolProperty->GetPropertyValue(InElementValue));
	}

	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(InProperty))
	{
		const int64 RawValue = EnumProperty->GetUnderlyingProperty()->GetSignedIntPropertyValue(InElementValue);
		return MakeString(Private::EnumValueName(EnumProperty->GetEnum(), RawValue));
	}

	if (const FByteProperty* ByteProperty = CastField<FByteProperty>(InProperty); ByteProperty && ByteProperty->Enum)
	{
		return MakeString(Private::EnumValueName(ByteProperty->Enum, ByteProperty->GetPropertyValue(InElementValue)));
	}

	// Integers a double can't hold exactly become exact decimal strings, so distinct values stay distinct.
	// uint64 is the only unsigned type that can exceed int64; smaller unsigned types read correctly through the signed path.
	if (const FUInt64Property* UInt64Property = CastField<FUInt64Property>(InProperty))
	{
		const uint64 Integer = UInt64Property->GetUnsignedIntPropertyValue(InElementValue);
		return Integer > static_cast<uint64>(Private::MaxExactDoubleInteger) ? MakeString(LexToString(Integer)) : MakeNumber(static_cast<double>(Integer));
	}

	if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(InProperty))
	{
		if (NumericProperty->IsFloatingPoint())
		{
			return MakeNumber(NumericProperty->GetFloatingPointPropertyValue(InElementValue));
		}
		const int64 Integer = NumericProperty->GetSignedIntPropertyValue(InElementValue);
		const bool bExact = Integer >= -Private::MaxExactDoubleInteger && Integer <= Private::MaxExactDoubleInteger;
		return bExact ? MakeNumber(static_cast<double>(Integer)) : MakeString(LexToString(Integer));
	}

	if (const FStrProperty* StrProperty = CastField<FStrProperty>(InProperty))
	{
		return MakeString(StrProperty->GetPropertyValue(InElementValue));
	}

	if (const FNameProperty* NameProperty = CastField<FNameProperty>(InProperty))
	{
		return MakeString(NameProperty->GetPropertyValue(InElementValue).ToString());
	}

	if (const FTextProperty* TextProperty = CastField<FTextProperty>(InProperty))
	{
		return MakeString(TextProperty->GetPropertyValue(InElementValue).ToString());
	}

	// An unloaded soft reference has no object, but its path still tells it apart from an unset one.
	if (const FSoftObjectProperty* SoftObjectProperty = CastField<FSoftObjectProperty>(InProperty))
	{
		const FSoftObjectPtr& SoftObject = SoftObjectProperty->GetPropertyValue(InElementValue);
		if (UObject* Object = SoftObject.Get())
		{
			return MakeObject(Object);
		}
		return SoftObject.IsNull() ? MakeNull() : MakeString(SoftObject.ToString());
	}

	if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(InProperty))
	{
		return MakeObject(ObjectProperty->GetObjectPropertyValue(InElementValue));
	}

	if (const FInterfaceProperty* InterfaceProperty = CastField<FInterfaceProperty>(InProperty))
	{
		return MakeObject(InterfaceProperty->GetPropertyValue(InElementValue).GetObject());
	}

	if (const FStructProperty* StructProperty = CastField<FStructProperty>(InProperty))
	{
		// Unresolved struct metadata can't be read or exported.
		if (StructProperty->Struct == nullptr)
		{
			return MakeNull();
		}
		// Subtypes such as FVector_NetQuantize (FHitResult::Location and friends) are laid out as an FVector; ones that add
		// fields, such as FPlane's W, aren't vectors.
		const UScriptStruct* Struct = StructProperty->Struct;
		if ((Struct->IsChildOf(TBaseStructure<FVector>::Get()) || Struct->IsChildOf(TVariantStructure<FVector3d>::Get()))
			&& Struct->GetStructureSize() == sizeof(FVector3d))
		{
			return MakeVector(*static_cast<const FVector3d*>(InElementValue));
		}
		if (Struct->IsChildOf(TVariantStructure<FVector3f>::Get()) && Struct->GetStructureSize() == sizeof(FVector3f))
		{
			return MakeVector(FVector(*static_cast<const FVector3f*>(InElementValue)));
		}
		if (StructProperty->Struct->IsChildOf(TBaseStructure<FRotator>::Get()))
		{
			return MakeRotator(*static_cast<const FRotator*>(InElementValue));
		}
	}

	return bDetach ? MakeDetached(FPropertyRef{ InProperty, InElementValue, false }) : MakePropertyRef(InProperty, InElementValue);
}

bool FValue::IsNull() const
{
	if (const TWeakObjectPtr<UObject>* Object = Storage.TryGet<TWeakObjectPtr<UObject>>())
	{
		return !Object->IsValid();
	}
	return Storage.IsType<FEmptyVariantState>();
}

bool FValue::IsTruthy() const
{
	switch (GetType())
	{
	case EValueType::Bool:
		return Storage.Get<bool>();
	case EValueType::Number:
		return Storage.Get<double>() != 0.0;
	case EValueType::String:
		return !Storage.Get<FString>().IsEmpty();
	case EValueType::Object:
		return Storage.Get<TWeakObjectPtr<UObject>>().IsValid();
	case EValueType::Vector:
	case EValueType::Rotator:
	case EValueType::PropertyRef:
		return true;
	default:
		return false;
	}
}

UObject* FValue::GetObject() const
{
	const TWeakObjectPtr<UObject>* Object = Storage.TryGet<TWeakObjectPtr<UObject>>();
	return Object != nullptr ? Object->Get() : nullptr;
}

FValue FValue::Detach() const
{
	const FPropertyRef* Ref = TryGetPropertyRef();
	return Ref != nullptr ? MakeDetached(*Ref) : *this;
}

bool FValue::TryGetNumber(double& OutNumber) const
{
	if (const double* Number = Storage.TryGet<double>())
	{
		OutNumber = *Number;
		return true;
	}
	if (const bool* bBool = Storage.TryGet<bool>())
	{
		OutNumber = *bBool ? 1.0 : 0.0;
		return true;
	}
	return false;
}

bool FValue::TryGetLocation(FVector& OutLocation) const
{
	if (const FVector* Vector = TryGetVector())
	{
		OutLocation = *Vector;
		return true;
	}
	if (const AActor* Actor = Cast<AActor>(GetObject()))
	{
		OutLocation = Actor->GetActorLocation();
		return true;
	}
	if (const USceneComponent* SceneComponent = Cast<USceneComponent>(GetObject()))
	{
		OutLocation = SceneComponent->GetComponentLocation();
		return true;
	}
	// Components without a transform of their own are where their actor is.
	if (const UActorComponent* Component = Cast<UActorComponent>(GetObject()))
	{
		if (const AActor* Owner = Component->GetOwner())
		{
			OutLocation = Owner->GetActorLocation();
			return true;
		}
	}
	return false;
}

bool FValue::TryGetDirection(FVector& OutDirection) const
{
	if (const FVector* Vector = TryGetVector())
	{
		// A (near-)zero vector has no direction.
		OutDirection = Vector->GetSafeNormal();
		return !OutDirection.IsZero();
	}
	if (const FRotator* Rotator = TryGetRotator())
	{
		OutDirection = Rotator->Vector();
		return true;
	}
	if (const AActor* Actor = Cast<AActor>(GetObject()))
	{
		OutDirection = Actor->GetActorForwardVector();
		return true;
	}
	if (const USceneComponent* SceneComponent = Cast<USceneComponent>(GetObject()))
	{
		OutDirection = SceneComponent->GetForwardVector();
		return true;
	}
	return false;
}

FString FValue::ToDisplayString(const FString& Format) const
{
	switch (GetType())
	{
	case EValueType::Null:
		return TEXT("-");
	case EValueType::Bool:
		return Storage.Get<bool>() ? TEXT("true") : TEXT("false");
	case EValueType::Number:
	{
		const double Number = Storage.Get<double>();
		FString Formatted;
		if (!Format.IsEmpty() && Private::FormatNumber(Number, Format, Formatted))
		{
			return Formatted;
		}
		if (!FMath::IsFinite(Number))
		{
			return Private::NonFiniteName(Number);
		}
		// Numbers this large have no fraction to round, and scaling them up could overflow.
		const double Rounded = FMath::RoundToDouble(Number * 100.0) / 100.0;
		return FString::SanitizeFloat(FMath::IsFinite(Rounded) ? Rounded : Number, 0);
	}
	case EValueType::String:
		return Storage.Get<FString>();
	case EValueType::Vector:
	{
		const FVector& Vector = Storage.Get<FVector>();
		return FString::Printf(TEXT("(%.0f, %.0f, %.0f)"), Vector.X, Vector.Y, Vector.Z);
	}
	case EValueType::Rotator:
	{
		const FRotator& Rotator = Storage.Get<FRotator>();
		return FString::Printf(TEXT("(P=%.0f Y=%.0f R=%.0f)"), Rotator.Pitch, Rotator.Yaw, Rotator.Roll);
	}
	case EValueType::Object:
	{
		const UObject* Object = GetObject();
		return Object != nullptr ? Object->GetName() : TEXT("-");
	}
	case EValueType::PropertyRef:
		return Private::ExportPropertyRefText(Storage.Get<FPropertyRef>());
	default:
		return FString();
	}
}

TSharedPtr<FJsonValue> FValue::ToJson() const
{
	auto NumberToJson = [](double Number) -> TSharedPtr<FJsonValue>
	{
		if (!FMath::IsFinite(Number))
		{
			return MakeShared<FJsonValueString>(Private::NonFiniteName(Number));
		}
		return MakeShared<FJsonValueNumber>(Number);
	};

	switch (GetType())
	{
	case EValueType::Bool:
		return MakeShared<FJsonValueBoolean>(Storage.Get<bool>());
	case EValueType::Number:
		return NumberToJson(Storage.Get<double>());
	case EValueType::String:
		return MakeShared<FJsonValueString>(Storage.Get<FString>());
	case EValueType::Vector:
	{
		const FVector& Vector = Storage.Get<FVector>();
		return MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{ NumberToJson(Vector.X), NumberToJson(Vector.Y), NumberToJson(Vector.Z) });
	}
	case EValueType::Rotator:
	{
		const FRotator& Rotator = Storage.Get<FRotator>();
		return MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{ NumberToJson(Rotator.Pitch), NumberToJson(Rotator.Yaw), NumberToJson(Rotator.Roll) });
	}
	case EValueType::PropertyRef:
	{
		const FPropertyRef& Ref = Storage.Get<FPropertyRef>();
		if (Ref.bStaticArray)
		{
			TArray<TSharedPtr<FJsonValue>> Elements;
			for (int32 Index = 0; Index < Ref.GetStaticArrayNum(); ++Index)
			{
				Elements.Add(FromElement(Ref.Property, Ref.GetStaticArrayElement(Index), /*bDetach*/ true).ToJson());
			}
			return MakeShared<FJsonValueArray>(Elements);
		}
		return MakeShared<FJsonValueString>(ToDisplayString());
	}
	case EValueType::Object:
		if (IsNull())
		{
			return MakeShared<FJsonValueNull>();
		}
		return MakeShared<FJsonValueString>(ToDisplayString());
	default:
		return MakeShared<FJsonValueNull>();
	}
}

} // namespace UE::LiveDebugView
