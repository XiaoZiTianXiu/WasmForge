// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Scripting/AnimGenOfflineScriptingUtils.h"

#include "Algo/StableSort.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineModule.h"
#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "CoreGlobals.h"
#include "EditConditionEvaluator.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "ISequencer.h"
#include "JsonObjectConverter.h"
#include "Kismet/KismetSystemLibrary.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "MVVM/CurveEditorExtension.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "Misc/FrameRate.h"
#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FrameTime.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/PackageName.h"
#include "Misc/Optional.h"
#include "Misc/ScopeLock.h"
#include "MovieScene.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneBinding.h"
#include "MovieSceneSection.h"
#include "MovieSceneSequence.h"
#include "MovieSceneSequenceID.h"
#include "MovieSceneTrack.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "ScopedTransaction.h"
#include "Sections/MovieSceneSubSection.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/UnrealTemplate.h"
#include "Tracks/MovieSceneSubTrack.h"
#include "UObject/Class.h"
#include "UObject/EnumProperty.h"
#include "UObject/FieldPathProperty.h"
#include "UObject/Package.h"
#include "UObject/PropertyOptional.h"
#include "UObject/PropertyPortFlags.h"
#include "UObject/ScriptInterface.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/Stack.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"

namespace UE::AnimGenOffline::Scripting
{
	namespace Private
	{
		constexpr int32 MaxNumCapturedLogLines = 16;
		const TCHAR* const ClosedDialogPrefix = TEXT("Message dialog closed");
		const TCHAR* const ClosedDialogTextMarker = TEXT(", text: ");

		// How much of a value a script passed is repeated in an error.
		constexpr int32 MaxNumQuotedCharacters = 120;

		// How deep a sub sequence may sit below the open root sequence and still be focused instead of opened.
		constexpr int32 MaxSubSequenceDepth = 8;

		// How deep the search for references in a struct goes before the struct counts as one that can hold references.
		constexpr int32 MaxStructDepth = 8;

		// The function name a wrapping script function reports its errors under, see FScopedScriptFunctionName. Game thread only.
		const TCHAR* ScopedScriptFunctionName = nullptr;

		const TCHAR* GetJsonTypeName(EJson Type)
		{
			switch (Type)
			{
			case EJson::Null:
				return TEXT("null");
			case EJson::String:
				return TEXT("a string");
			case EJson::Number:
				return TEXT("a number");
			case EJson::Boolean:
				return TEXT("a boolean");
			case EJson::Array:
				return TEXT("an array");
			case EJson::Object:
				return TEXT("an object");
			default:
				return TEXT("nothing");
			}
		}

		// The enum behind an enum or enum backed numeric property, with the numeric property that stores its value.
		const UEnum* GetPropertyEnum(const FProperty* Property, const FNumericProperty*& OutUnderlyingProperty)
		{
			OutUnderlyingProperty = nullptr;
			if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
			{
				OutUnderlyingProperty = EnumProperty->GetUnderlyingProperty();
				return EnumProperty->GetEnum();
			}
			if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(Property))
			{
				if (NumericProperty->IsEnum())
				{
					OutUnderlyingProperty = NumericProperty;
					return NumericProperty->GetIntPropertyEnum();
				}
			}
			return nullptr;
		}

		// The value names an agent may pass for an enum, without the hidden entries and the implicit MAX entry.
		void GetEnumValueNames(const UEnum& Enum, TArray<FString>& OutNames)
		{
			const int32 NumEntries = Enum.ContainsExistingMax() ? Enum.NumEnums() - 1 : Enum.NumEnums();
			OutNames.Reset(NumEntries);
			for (int32 EntryIndex = 0; EntryIndex < NumEntries; ++EntryIndex)
			{
				if (!Enum.HasMetaData(TEXT("Hidden"), EntryIndex))
				{
					OutNames.Add(Enum.GetNameStringByIndex(EntryIndex));
				}
			}
		}

		// Matches the short name, the qualified name or the display name of an enum entry, ignoring case.
		bool FindEnumValue(const UEnum& Enum, const FString& Text, int64& OutValue)
		{
			if (Text.Len() >= NAME_SIZE)
			{
				return false;
			}
			const int64 NamedValue = Enum.GetValueByNameString(Text);
			if (NamedValue != INDEX_NONE)
			{
				OutValue = NamedValue;
				return true;
			}
			const int32 NumEntries = Enum.ContainsExistingMax() ? Enum.NumEnums() - 1 : Enum.NumEnums();
			for (int32 EntryIndex = 0; EntryIndex < NumEntries; ++EntryIndex)
			{
				if (Enum.GetNameStringByIndex(EntryIndex).Equals(Text, ESearchCase::IgnoreCase) ||
					Enum.GetDisplayNameTextByIndex(EntryIndex).ToString().Equals(Text, ESearchCase::IgnoreCase))
				{
					OutValue = Enum.GetValueByIndex(EntryIndex);
					return true;
				}
			}
			return false;
		}

		bool IsNoneText(const FString& Text)
		{
			return Text.IsEmpty() || Text.Equals(TEXT("None"), ESearchCase::IgnoreCase);
		}

		// A property the details panel masks, such as an access token. Its value is never exported.
		bool IsSecretProperty(const FProperty* Property)
		{
			return Property && Property->HasMetaData(TEXT("PasswordField"));
		}

		// What stands in for the value of a secret property that holds something. An empty secret exports as empty text.
		TSharedRef<FJsonValue> MakeRedactedValue(const FProperty& Property, const void* Value)
		{
			FString ValueText;
			if (Value)
			{
				Property.ExportTextItem_Direct(ValueText, Value, nullptr, nullptr, PPF_None);
			}
			const bool bIsEmpty = ValueText.IsEmpty() || ValueText == TEXT("\"\"") || ValueText == TEXT("()") || ValueText == TEXT("None");
			return MakeShared<FJsonValueString>(bIsEmpty ? FString() : FString(RedactedValueText));
		}

		// Completes /Game/Folder/Asset to /Game/Folder/Asset.Asset, the form in which references are exported.
		FString NormalizeObjectPathText(const FString& PathText)
		{
			FString Trimmed = PathText.TrimStartAndEnd();
			int32 CharIndex = INDEX_NONE;
			if (Trimmed.StartsWith(TEXT("/")) && !Trimmed.EndsWith(TEXT("/")) && !Trimmed.FindChar(TEXT('.'), CharIndex)
				&& !Trimmed.FindChar(TEXT(':'), CharIndex))
			{
				const FString ShortName = FPackageName::GetShortName(FStringView(Trimmed));
				Trimmed.Append(TEXT("."));
				Trimmed.Append(ShortName);
			}
			return Trimmed;
		}

		// Checks that text has the form of an object path before anything looks it up. Loading malformed text can end the editor.
		bool ValidateObjectPathText(const FString& PathText, FString& OutError)
		{
			FText Reason;
			if (PathText.Len() >= NAME_SIZE || !PathText.StartsWith(TEXT("/")) || PathText.Contains(TEXT("//"))
				|| !FPackageName::IsValidObjectPath(PathText, &Reason))
			{
				OutError = FString::Printf(TEXT("got %s, which is not an object path such as /Game/Folder/Asset.Asset. %s"),
					*PathText.Left(MaxNumQuotedCharacters), *Reason.ToString());
				return false;
			}
			return true;
		}

		// Finds an object by path, loading its package when that exists. A path that names nothing creates no package.
		UObject* FindOrLoadObject(const FString& PathText)
		{
			if (UObject* LoadedObject = StaticFindObject(UObject::StaticClass(), nullptr, *PathText))
			{
				return LoadedObject;
			}
			const FString PackageName = FPackageName::ObjectPathToPackageName(PathText);
			if (FPackageName::IsScriptPackage(PackageName) || FPackageName::IsMemoryPackage(PackageName) || !FPackageName::DoesPackageExist(PackageName))
			{
				return nullptr;
			}
			return StaticLoadObject(UObject::StaticClass(), nullptr, *PathText, nullptr, LOAD_NoWarn | LOAD_Quiet);
		}

		// Object and class references export as path strings so a read never recurses into another object.
		TSharedPtr<FJsonValue> ExportObjectReference(FProperty* Property, const void* Value)
		{
			if (Property && IsSecretProperty(Property))
			{
				return MakeRedactedValue(*Property, Value);
			}
			if (const FSoftObjectProperty* SoftObjectProperty = CastField<FSoftObjectProperty>(Property))
			{
				const FSoftObjectPath Path = SoftObjectProperty->GetPropertyValue(Value).ToSoftObjectPath();
				if (Path.IsNull())
				{
					return MakeShared<FJsonValueNull>();
				}
				return MakeShared<FJsonValueString>(Path.ToString());
			}
			if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
			{
				return MakeJsonObjectPath(ObjectProperty->GetObjectPropertyValue(Value));
			}
			if (Property && Value && Property->IsA<FInterfaceProperty>())
			{
				return MakeJsonObjectPath(static_cast<const FScriptInterface*>(Value)->GetObject());
			}
			return nullptr;
		}

		// The whole numbers an integer property holds, as its lowest value and the value after its highest. False for other properties.
		bool GetIntegerRange(const FNumericProperty& Property, double& OutMinValue, double& OutEndValue)
		{
			if (Property.IsA<FInt8Property>())
			{
				OutMinValue = -128.0;
				OutEndValue = 128.0;
			}
			else if (Property.IsA<FByteProperty>())
			{
				OutMinValue = 0.0;
				OutEndValue = 256.0;
			}
			else if (Property.IsA<FInt16Property>())
			{
				OutMinValue = -32768.0;
				OutEndValue = 32768.0;
			}
			else if (Property.IsA<FUInt16Property>())
			{
				OutMinValue = 0.0;
				OutEndValue = 65536.0;
			}
			else if (Property.IsA<FIntProperty>())
			{
				OutMinValue = -2147483648.0;
				OutEndValue = 2147483648.0;
			}
			else if (Property.IsA<FUInt32Property>())
			{
				OutMinValue = 0.0;
				OutEndValue = 4294967296.0;
			}
			else if (Property.IsA<FInt64Property>())
			{
				OutMinValue = -9223372036854775808.0;
				OutEndValue = 9223372036854775808.0;
			}
			else if (Property.IsA<FUInt64Property>())
			{
				OutMinValue = 0.0;
				OutEndValue = 18446744073709551616.0;
			}
			else
			{
				return false;
			}
			return true;
		}

		// Checks that a JSON number is finite and that the property can hold it. The converter would narrow it without a word.
		bool ValidateNumber(const FNumericProperty& Property, double Number, FString& OutError)
		{
			if (!FMath::IsFinite(Number))
			{
				OutError = TEXT("expects a finite number");
				return false;
			}
			if (Property.IsFloatingPoint())
			{
				if (Property.IsA<FFloatProperty>() && FMath::Abs(Number) > static_cast<double>(TNumericLimits<float>::Max()))
				{
					OutError = FString::Printf(TEXT("expects a number that fits a float, and %g does not"), Number);
					return false;
				}
				return true;
			}
			double MinValue = 0.0;
			double EndValue = 0.0;
			if (!GetIntegerRange(Property, MinValue, EndValue))
			{
				return true;
			}
			if (FMath::FloorToDouble(Number) != Number)
			{
				OutError = FString::Printf(TEXT("expects a whole number, got %g"), Number);
				return false;
			}
			if (Number < MinValue || Number >= EndValue)
			{
				OutError = FString::Printf(TEXT("expects a whole number from %.0f to %.0f, got %.0f"), MinValue, EndValue - 1.0, Number);
				return false;
			}
			return true;
		}

		bool CanStructHoldReferences(const UStruct* Struct, int32 Depth);

		// Whether a value of the property can refer to an object or an asset, at any depth.
		bool CanPropertyHoldReferences(const FProperty* Property, int32 Depth)
		{
			if (!Property || Property->IsA<FObjectPropertyBase>() || Property->IsA<FInterfaceProperty>() || Property->IsA<FDelegateProperty>()
				|| Property->IsA<FMulticastDelegateProperty>() || Property->IsA<FFieldPathProperty>())
			{
				return true;
			}
			if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
			{
				return CanStructHoldReferences(StructProperty->Struct, Depth + 1);
			}
			if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
			{
				return CanPropertyHoldReferences(ArrayProperty->Inner, Depth);
			}
			if (const FSetProperty* SetProperty = CastField<FSetProperty>(Property))
			{
				return CanPropertyHoldReferences(SetProperty->ElementProp, Depth);
			}
			if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
			{
				return CanPropertyHoldReferences(MapProperty->KeyProp, Depth) || CanPropertyHoldReferences(MapProperty->ValueProp, Depth);
			}
			if (const FOptionalProperty* OptionalProperty = CastField<FOptionalProperty>(Property))
			{
				return CanPropertyHoldReferences(OptionalProperty->GetValueProperty(), Depth);
			}
			return false;
		}

		// A struct that reports object references through native code, such as an instanced struct, holds them out of sight
		// of its reflected members, so it counts as one that can hold references.
		bool CanStructHoldReferences(const UStruct* Struct, int32 Depth)
		{
			const UScriptStruct* ScriptStruct = Cast<const UScriptStruct>(Struct);
			if (!Struct || Depth > MaxStructDepth || Struct == FInstancedStruct::StaticStruct()
				|| Struct == TBaseStructure<FSoftObjectPath>::Get() || Struct == TBaseStructure<FSoftClassPath>::Get()
				|| (ScriptStruct && (ScriptStruct->StructFlags & STRUCT_AddStructReferencedObjects) != 0))
			{
				return true;
			}
			for (TFieldIterator<FProperty> MemberIt(Struct); MemberIt; ++MemberIt)
			{
				if (CanPropertyHoldReferences(*MemberIt, Depth))
				{
					return true;
				}
			}
			return false;
		}

		// A struct given as text goes through the text import of the engine, which loads what the text names and asserts on
		// an over long name. Only short text for a struct that holds no reference is let through.
		bool ValidateStructText(const UScriptStruct& Struct, const FString& Text, FString& OutError)
		{
			if (Text.Len() >= NAME_SIZE)
			{
				OutError = FString::Printf(TEXT("expects text of fewer than %d characters for its %s value, got %d characters"),
					NAME_SIZE, *Struct.GetName(), Text.Len());
				return false;
			}
			if (CanStructHoldReferences(&Struct, 0))
			{
				OutError = FString::Printf(TEXT("expects a JSON object with the members of %s, text is refused for a struct that can hold references"),
					*Struct.GetName());
				return false;
			}
			return true;
		}

		// The struct an instanced struct holds once a JSON object is imported into it: the one _structType names, else its current one.
		// The text of _structType is checked before it is looked up, and it must name a struct that is loaded.
		bool ResolveInstancedStructType(const FJsonObject& Members, const FInstancedStruct* CurrentValue, const UScriptStruct*& OutStruct, FString& OutError)
		{
			OutStruct = CurrentValue ? CurrentValue->GetScriptStruct() : nullptr;
			const TSharedPtr<FJsonValue> TypeValue = Members.TryGetField(TEXT("_structType"));
			if (!TypeValue.IsValid())
			{
				return true;
			}
			if (TypeValue->Type != EJson::String)
			{
				OutError = FString::Printf(TEXT("expects the path of a struct as _structType, got %s"), GetJsonTypeName(TypeValue->Type));
				return false;
			}
			const FString TypePath = TypeValue->AsString();
			FString PathError;
			if (!ValidateObjectPathText(TypePath, PathError))
			{
				OutError = FString::Printf(TEXT("expects the path of a struct as _structType, such as /Script/Module.StructName, and %s"), *PathError);
				return false;
			}
			OutStruct = FindObject<UScriptStruct>(nullptr, *TypePath);
			if (!OutStruct)
			{
				OutError = FString::Printf(TEXT("names the struct %s as _structType, and no such struct is loaded"), *TypePath.Left(MaxNumQuotedCharacters));
				return false;
			}
			return true;
		}

		// Returns true when it wrote the value or reported a failure in OutError. False leaves the conversion to
		// FJsonObjectConverter, after the JSON type was checked here so a wrong type is never coerced silently.
		bool ImportScalarValue(const TSharedPtr<FJsonValue>& JsonValue, FProperty* Property, void* Value, FString& OutError)
		{
			if (!JsonValue.IsValid() || !Property || !Value)
			{
				return false;
			}
			const EJson JsonType = JsonValue->Type;

			// The placeholder a secret exports as stands for the value it has, so passing it back keeps that value.
			if (IsSecretProperty(Property) && JsonType == EJson::String && JsonValue->AsString() == RedactedValueText)
			{
				return true;
			}

			// The converter hands every map key over as a JSON string and parses it itself.
			const FMapProperty* OwnerMap = Property->GetOwner<FMapProperty>();
			const bool bIsMapKey = OwnerMap && OwnerMap->KeyProp == Property && JsonType == EJson::String;

			const FNumericProperty* UnderlyingProperty = nullptr;
			if (const UEnum* Enum = GetPropertyEnum(Property, UnderlyingProperty))
			{
				int64 EnumValue = 0;
				bool bFound = false;
				if (JsonType == EJson::String)
				{
					bFound = FindEnumValue(*Enum, JsonValue->AsString(), EnumValue);
				}
				else if (JsonType == EJson::Number)
				{
					const double EnumNumber = JsonValue->AsNumber();
					if (FMath::IsFinite(EnumNumber) && FMath::FloorToDouble(EnumNumber) == EnumNumber && FMath::Abs(EnumNumber) < 2147483648.0)
					{
						EnumValue = static_cast<int64>(EnumNumber);
						bFound = Enum->IsValidEnumValue(EnumValue);
					}
				}
				if (!bFound || !UnderlyingProperty)
				{
					TArray<FString> ValueNames;
					GetEnumValueNames(*Enum, ValueNames);
					OutError = FString::Printf(TEXT("expects one of the %s values %s"), *Enum->GetName(), *FString::Join(ValueNames, TEXT(", ")));
					return true;
				}
				UnderlyingProperty->SetIntPropertyValue(Value, EnumValue);
				return true;
			}

			if (Property->IsA<FBoolProperty>())
			{
				if (JsonType != EJson::Boolean && !bIsMapKey)
				{
					OutError = FString::Printf(TEXT("expects true or false, got %s"), GetJsonTypeName(JsonType));
					return true;
				}
				return false;
			}
			if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(Property))
			{
				if (JsonType != EJson::Number && !bIsMapKey)
				{
					OutError = FString::Printf(TEXT("expects a number, got %s"), GetJsonTypeName(JsonType));
					return true;
				}

				// A key of a map arrives as text. The converter checks the range of a whole number key itself, a decimal key is checked here.
				const bool bDecimalKey = JsonType != EJson::Number && NumericProperty->IsFloatingPoint();
				if (JsonType == EJson::Number || bDecimalKey)
				{
					const double Number = bDecimalKey ? FCString::Atod(*JsonValue->AsString()) : JsonValue->AsNumber();
					return !ValidateNumber(*NumericProperty, Number, OutError);
				}
				return false;
			}
			if (const FNameProperty* NameProperty = CastField<FNameProperty>(Property))
			{
				if (JsonType != EJson::String)
				{
					OutError = FString::Printf(TEXT("expects a string, got %s"), GetJsonTypeName(JsonType));
					return true;
				}

				// A name of NAME_SIZE characters or more makes the engine assert, so the text is measured before it becomes a name.
				const FString NameText = JsonValue->AsString();
				if (NameText.Len() >= NAME_SIZE)
				{
					OutError = FString::Printf(TEXT("expects a name of fewer than %d characters, got %d characters"), NAME_SIZE, NameText.Len());
					return true;
				}
				NameProperty->SetPropertyValue(Value, FName(*NameText));
				return true;
			}
			if (Property->IsA<FStrProperty>() || Property->IsA<FTextProperty>())
			{
				if (JsonType != EJson::String)
				{
					OutError = FString::Printf(TEXT("expects a string, got %s"), GetJsonTypeName(JsonType));
					return true;
				}
				return false;
			}
			if (Property->IsA<FOptionalProperty>())
			{
				// The converter unsets an optional for null and comes back here with the property of its value.
				return false;
			}
			if (Property->IsA<FDelegateProperty>() || Property->IsA<FMulticastDelegateProperty>() || Property->IsA<FFieldPathProperty>())
			{
				OutError = TEXT("has a type that a script cannot set");
				return true;
			}

			// A soft object path struct names an asset that may not exist yet, such as an export target, so only its form is checked.
			const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
			const UScriptStruct* ScriptStruct = StructProperty ? StructProperty->Struct.Get() : nullptr;
			const bool bSoftPathStruct = ScriptStruct
				&& (ScriptStruct == TBaseStructure<FSoftObjectPath>::Get() || ScriptStruct == TBaseStructure<FSoftClassPath>::Get());
			if (bSoftPathStruct && JsonType != EJson::String && JsonType != EJson::Null)
			{
				OutError = FString::Printf(TEXT("expects an object path string or null, got %s"), GetJsonTypeName(JsonType));
				return true;
			}
			if (ScriptStruct && !bSoftPathStruct && JsonType == EJson::String)
			{
				// Text that passes is short and can name no object, so the text import of the converter is safe for it.
				return !ValidateStructText(*ScriptStruct, JsonValue->AsString(), OutError);
			}
			if (ScriptStruct == FInstancedStruct::StaticStruct() && JsonType == EJson::Object)
			{
				const TSharedPtr<FJsonObject>& Members = JsonValue->AsObject();
				const UScriptStruct* InnerStruct = nullptr;
				return Members.IsValid() && !ResolveInstancedStructType(*Members, static_cast<const FInstancedStruct*>(Value), InnerStruct, OutError);
			}
			if (bSoftPathStruct && (JsonType == EJson::String || JsonType == EJson::Null))
			{
				const FString StructPathText = JsonType == EJson::String ? NormalizeObjectPathText(JsonValue->AsString()) : FString();
				FSoftObjectPath* StructPath = static_cast<FSoftObjectPath*>(Value);
				if (IsNoneText(StructPathText))
				{
					StructPath->Reset();
					return true;
				}
				if (!ValidateObjectPathText(StructPathText, OutError))
				{
					return true;
				}
				StructPath->SetPath(StructPathText);
				if (StructPath->IsNull())
				{
					OutError = TEXT("could not be read as an object path such as /Game/Folder/Asset.Asset");
				}
				return true;
			}

			if (const FInterfaceProperty* InterfaceProperty = CastField<FInterfaceProperty>(Property))
			{
				if (JsonType != EJson::Null && JsonType != EJson::String)
				{
					OutError = FString::Printf(TEXT("expects an object path string or null, got %s"), GetJsonTypeName(JsonType));
					return true;
				}
				FScriptInterface* Interface = static_cast<FScriptInterface*>(Value);
				// Text exported by the engine has the form Class'Path', which is cut down to the path.
				const FString InterfacePathText = JsonType == EJson::String
					? NormalizeObjectPathText(FPackageName::ExportTextPathToObjectPath(JsonValue->AsString().TrimStartAndEnd()))
					: FString();
				if (IsNoneText(InterfacePathText))
				{
					*Interface = FScriptInterface();
					return true;
				}
				const UObject* CurrentImplementer = Interface->GetObject();
				if (CurrentImplementer && CurrentImplementer->GetPathName().Equals(InterfacePathText, ESearchCase::IgnoreCase))
				{
					return true;
				}
				if (!ValidateObjectPathText(InterfacePathText, OutError))
				{
					return true;
				}
				UClass* InterfaceClass = InterfaceProperty->InterfaceClass;
				UObject* Implementer = FindOrLoadObject(InterfacePathText);
				if (!Implementer)
				{
					OutError = FString::Printf(TEXT("no object was found at the path %s"), *InterfacePathText.Left(MaxNumQuotedCharacters));
					return true;
				}
				if (!InterfaceClass || !Implementer->GetClass()->ImplementsInterface(InterfaceClass))
				{
					OutError = FString::Printf(TEXT("expects an object that implements %s, and %s does not"), *GetNameSafe(InterfaceClass), *InterfacePathText);
					return true;
				}
				Interface->SetObject(Implementer);
				Interface->SetInterface(Implementer->GetInterfaceAddress(InterfaceClass));
				return true;
			}

			const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property);
			if (!ObjectProperty)
			{
				if (JsonType == EJson::Null)
				{
					OutError = TEXT("does not accept null");
					return true;
				}
				return false;
			}
			if (JsonType != EJson::Null && JsonType != EJson::String)
			{
				OutError = FString::Printf(TEXT("expects an object path string or null, got %s"), GetJsonTypeName(JsonType));
				return true;
			}
			const FString PathText = JsonType == EJson::String ? NormalizeObjectPathText(JsonValue->AsString()) : FString();
			const bool bClear = IsNoneText(PathText);
			if (const FSoftObjectProperty* SoftObjectProperty = CastField<FSoftObjectProperty>(Property))
			{
				if (bClear)
				{
					SoftObjectProperty->SetPropertyValue(Value, FSoftObjectPtr());
					return true;
				}

				// The path the property already holds passes back unchanged, also when the asset it names is gone.
				if (SoftObjectProperty->GetPropertyValue(Value).ToSoftObjectPath().ToString().Equals(PathText, ESearchCase::IgnoreCase))
				{
					return true;
				}
				if (!ValidateObjectPathText(PathText, OutError))
				{
					return true;
				}
				const FSoftObjectPath SoftPath(PathText);
				if (SoftPath.IsNull())
				{
					OutError = TEXT("could not be read as an object path such as /Game/Folder/Asset.Asset");
					return true;
				}
				if (const FSoftClassProperty* SoftClassProperty = CastField<FSoftClassProperty>(Property))
				{
					const UClass* ReferencedClass = Cast<UClass>(FindOrLoadObject(PathText));
					if (!ReferencedClass || (SoftClassProperty->MetaClass && !ReferencedClass->IsChildOf(SoftClassProperty->MetaClass)))
					{
						OutError = FString::Printf(TEXT("expects a class derived from %s, and %s is not one"), *GetNameSafe(SoftClassProperty->MetaClass), *PathText);
						return true;
					}
				}
				else
				{
					// The asset stays unloaded, the asset registry knows its class.
					const UClass* RequiredClass = SoftObjectProperty->PropertyClass;
					const UObject* LoadedObject = SoftPath.ResolveObject();
					const FAssetData AssetData = LoadedObject ? FAssetData(LoadedObject) : IAssetRegistry::GetChecked().GetAssetByObjectPath(SoftPath);
					if (!AssetData.IsValid())
					{
						OutError = FString::Printf(TEXT("no asset was found at the path %s"), *PathText);
						return true;
					}
					const bool bHasRequiredClass = !RequiredClass || (LoadedObject ? LoadedObject->IsA(RequiredClass) : AssetData.IsInstanceOf(RequiredClass));
					if (RequiredClass && !bHasRequiredClass)
					{
						OutError = FString::Printf(TEXT("expects a %s, but %s is a %s"), *RequiredClass->GetName(), *PathText,
							*AssetData.AssetClassPath.GetAssetName().ToString());
						return true;
					}
				}
				SoftObjectProperty->SetPropertyValue(Value, FSoftObjectPtr(SoftPath));
				return true;
			}

			// The refusals come before the lookup, so a property that can never be set by path never loads anything.
			const UObject* CurrentObject = ObjectProperty->GetObjectPropertyValue(Value);
			const bool bInstanced = Property->HasAnyPropertyFlags(CPF_InstancedReference | CPF_PersistentInstance);
			const TCHAR* InstancedError = TEXT("holds an instanced sub object, which cannot be pointed at another object. Use the function that replaces it");
			if (bClear)
			{
				if (CurrentObject && bInstanced)
				{
					OutError = InstancedError;
					return true;
				}
				if (CurrentObject && Property->HasAnyPropertyFlags(CPF_NoClear))
				{
					OutError = TEXT("cannot be cleared");
					return true;
				}
				ObjectProperty->SetObjectPropertyValue(Value, nullptr);
				return true;
			}
			if (CurrentObject && CurrentObject->GetPathName().Equals(PathText, ESearchCase::IgnoreCase))
			{
				return true;
			}
			if (bInstanced)
			{
				OutError = InstancedError;
				return true;
			}

			UObject* ReferencedObject = nullptr;
			if (Property->IsA<FClassProperty>() && FPackageName::IsShortPackageName(PathText))
			{
				ReferencedObject = PathText.Len() < NAME_SIZE ? FindFirstObject<UClass>(*PathText, EFindFirstObjectOptions::NativeFirst) : nullptr;
			}
			else if (ValidateObjectPathText(PathText, OutError))
			{
				ReferencedObject = FindOrLoadObject(PathText);
			}
			else
			{
				return true;
			}
			if (!ReferencedObject)
			{
				OutError = FString::Printf(TEXT("no object was found at the path %s"), *PathText.Left(MaxNumQuotedCharacters));
				return true;
			}
			const UClass* RequiredClass = ObjectProperty->PropertyClass;
			if (RequiredClass && !ReferencedObject->IsA(RequiredClass))
			{
				OutError = FString::Printf(TEXT("expects a %s, but %s is a %s"), *RequiredClass->GetName(), *PathText, *ReferencedObject->GetClass()->GetName());
				return true;
			}
			if (const FClassProperty* ClassProperty = CastField<FClassProperty>(Property))
			{
				const UClass* ReferencedClass = Cast<UClass>(ReferencedObject);
				if (!ReferencedClass || (ClassProperty->MetaClass && !ReferencedClass->IsChildOf(ClassProperty->MetaClass)))
				{
					OutError = FString::Printf(TEXT("expects a class derived from %s"), *GetNameSafe(ClassProperty->MetaClass));
					return true;
				}
			}
			ObjectProperty->SetObjectPropertyValue(Value, ReferencedObject);
			return true;
		}

		// Brings a number back into its ClampMin and ClampMax range. Returns true with both numbers set when the value changed.
		bool ClampNumericValue(const FProperty& Property, void* Value, double& OutRequestedValue, double& OutAppliedValue);

		// Brings every number inside a struct or an array back into its range. PathBuffer holds the path of Value and is restored
		// before the call returns, so one buffer serves the whole walk. OutClampedValues, when set, receives each clamped number.
		void ClampNestedValues(const FProperty& Property, void* Value, FString& PathBuffer, TArray<FClampedPropertyValue>* OutClampedValues)
		{
			if (!Value)
			{
				return;
			}
			const int32 PathLength = PathBuffer.Len();
			if (const FStructProperty* StructProperty = CastField<FStructProperty>(&Property))
			{
				for (TFieldIterator<FProperty> MemberIt(StructProperty->Struct); MemberIt; ++MemberIt)
				{
					PathBuffer.AppendChar(TEXT('.'));
					PathBuffer.Append(MemberIt->GetName());
					ClampNestedValues(**MemberIt, MemberIt->ContainerPtrToValuePtr<void>(Value), PathBuffer, OutClampedValues);
					PathBuffer.LeftInline(PathLength, EAllowShrinking::No);
				}
			}
			else if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property))
			{
				FScriptArrayHelper ArrayHelper(ArrayProperty, Value);
				for (int32 ElementIndex = 0; ElementIndex < ArrayHelper.Num(); ++ElementIndex)
				{
					PathBuffer.Appendf(TEXT("[%d]"), ElementIndex);
					ClampNestedValues(*ArrayProperty->Inner, ArrayHelper.GetRawPtr(ElementIndex), PathBuffer, OutClampedValues);
					PathBuffer.LeftInline(PathLength, EAllowShrinking::No);
				}
			}
			else
			{
				double RequestedValue = 0.0;
				double AppliedValue = 0.0;
				if (ClampNumericValue(Property, Value, RequestedValue, AppliedValue) && OutClampedValues)
				{
					FClampedPropertyValue& Clamped = OutClampedValues->AddDefaulted_GetRef();
					Clamped.PropertyPath = PathBuffer;
					Clamped.RequestedValue = RequestedValue;
					Clamped.AppliedValue = AppliedValue;
				}
			}
		}

		bool IsReferenceProperty(const FProperty& Property)
		{
			return Property.IsA<FObjectPropertyBase>() || Property.IsA<FInterfaceProperty>();
		}

		// A soft path struct names an asset by its path, so null clears it the way it clears a reference.
		bool IsSoftPathStructProperty(const FProperty& Property)
		{
			const FStructProperty* StructProperty = CastField<FStructProperty>(&Property);
			const UScriptStruct* ScriptStruct = StructProperty ? StructProperty->Struct.Get() : nullptr;
			return ScriptStruct && (ScriptStruct == TBaseStructure<FSoftObjectPath>::Get() || ScriptStruct == TBaseStructure<FSoftClassPath>::Get());
		}

		// Refuses a JSON array for a property that holds one value. The converter would read its first element and drop the rest.
		// A fixed size array takes an array with no more elements than it has room for.
		bool ValidateJsonArrayShape(const FJsonValue& JsonValue, const FProperty& Property, FString& OutError)
		{
			if (JsonValue.Type != EJson::Array || Property.IsA<FArrayProperty>() || Property.IsA<FSetProperty>() || Property.IsA<FOptionalProperty>())
			{
				return true;
			}
			if (Property.ArrayDim != 1)
			{
				const int32 NumElements = JsonValue.AsArray().Num();
				if (NumElements > Property.ArrayDim)
				{
					OutError = FString::Printf(TEXT("has room for %d elements, got an array of %d"), Property.ArrayDim, NumElements);
					return false;
				}
				return true;
			}

			// A struct without reflected members has a JSON form of its own, which the converter checks.
			const FStructProperty* StructProperty = CastField<FStructProperty>(&Property);
			const UScriptStruct* ScriptStruct = StructProperty ? StructProperty->Struct.Get() : nullptr;
			if (ScriptStruct && !ScriptStruct->PropertyLink && ScriptStruct != FInstancedStruct::StaticStruct())
			{
				return true;
			}
			OutError = FString::Printf(TEXT("expects %s, got an array"),
				ScriptStruct || Property.IsA<FMapProperty>() ? TEXT("an object") : TEXT("a single value"));
			return false;
		}

		bool PrepareNestedValue(const TSharedPtr<FJsonValue>& JsonValue, const FProperty& Property, void* Value, FString& OutError);

		// Checks the members a JSON object names for a struct, and clears the references it names as null. Value is null when
		// there is nothing to clear. Reserved keys, which start with an underscore, are passed over on request.
		bool PrepareStructMembers(const FJsonObject& Members, const UStruct& Struct, void* Value, bool bSkipReservedKeys, FString& OutError)
		{
			for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& MemberPair : Members.Values)
			{
				const TCHAR* MemberName = *MemberPair.Key;
				if (bSkipReservedKeys && MemberName[0] == TEXT('_'))
				{
					continue;
				}
				const FProperty* Member = Struct.FindPropertyByName(FName(MemberName, FNAME_Find));
				if (!Member)
				{
					TArray<FString> MemberNames;
					for (TFieldIterator<FProperty> MemberIt(&Struct); MemberIt; ++MemberIt)
					{
						MemberNames.Add(MemberIt->GetName());
					}
					OutError = FString::Printf(TEXT("has no member named %s. Members of %s: %s"), *FString(MemberName).Left(MaxNumQuotedCharacters),
						*Struct.GetName(), *FString::Join(MemberNames, TEXT(", ")));
					return false;
				}
				void* MemberValue = Value ? Member->ContainerPtrToValuePtr<void>(Value) : nullptr;
				if (!MemberPair.Value.IsValid() || MemberPair.Value->IsNull())
				{
					if (!IsReferenceProperty(*Member) && !IsSoftPathStructProperty(*Member))
					{
						OutError = FString::Printf(TEXT("does not accept null for its member %s"), *Member->GetName());
						return false;
					}
					if (MemberValue)
					{
						Member->ClearValue(MemberValue);
					}
					continue;
				}
				if (!PrepareNestedValue(MemberPair.Value, *Member, MemberValue, OutError))
				{
					return false;
				}
			}
			return true;
		}

		// Checks what the converter passes over in silence: a struct member that does not exist, a null where no reference is and an
		// array for one value. A null clears a reference in Value. Value is null inside a map or a set, which only checks.
		bool PrepareNestedValue(const TSharedPtr<FJsonValue>& JsonValue, const FProperty& Property, void* Value, FString& OutError)
		{
			if (!JsonValue.IsValid())
			{
				return true;
			}
			if (!ValidateJsonArrayShape(*JsonValue, Property, OutError))
			{
				return false;
			}
			if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property))
			{
				const TArray<TSharedPtr<FJsonValue>>* ElementValues = nullptr;
				if (!JsonValue->TryGetArray(ElementValues) || !ElementValues || !ArrayProperty->Inner)
				{
					return true;
				}
				TOptional<FScriptArrayHelper> ArrayHelper;
				if (Value)
				{
					ArrayHelper.Emplace(ArrayProperty, Value);
					ArrayHelper->Resize(ElementValues->Num());
				}
				const bool bReferenceElements = IsReferenceProperty(*ArrayProperty->Inner) || IsSoftPathStructProperty(*ArrayProperty->Inner);
				for (int32 ElementIndex = 0; ElementIndex < ElementValues->Num(); ++ElementIndex)
				{
					void* ElementMemory = ArrayHelper.IsSet() ? ArrayHelper->GetRawPtr(ElementIndex) : nullptr;
					const TSharedPtr<FJsonValue>& ElementValue = (*ElementValues)[ElementIndex];
					if (!ElementValue.IsValid() || ElementValue->IsNull())
					{
						if (!bReferenceElements)
						{
							OutError = FString::Printf(TEXT("does not accept null as element %d"), ElementIndex);
							return false;
						}
						if (ElementMemory)
						{
							ArrayProperty->Inner->ClearValue(ElementMemory);
						}
						continue;
					}
					if (!PrepareNestedValue(ElementValue, *ArrayProperty->Inner, ElementMemory, OutError))
					{
						return false;
					}
				}
				return true;
			}

			// The converter empties a set and a map before it fills them, so there is no value to prepare, only JSON to check.
			if (const FSetProperty* SetProperty = CastField<FSetProperty>(&Property))
			{
				const TArray<TSharedPtr<FJsonValue>>* ElementValues = nullptr;
				if (!JsonValue->TryGetArray(ElementValues) || !ElementValues || !SetProperty->ElementProp)
				{
					return true;
				}
				const bool bReferenceElements = IsReferenceProperty(*SetProperty->ElementProp);
				for (int32 ElementIndex = 0; ElementIndex < ElementValues->Num(); ++ElementIndex)
				{
					const TSharedPtr<FJsonValue>& ElementValue = (*ElementValues)[ElementIndex];
					if (!ElementValue.IsValid() || ElementValue->IsNull())
					{
						if (!bReferenceElements)
						{
							OutError = FString::Printf(TEXT("does not accept null as element %d"), ElementIndex);
							return false;
						}
						continue;
					}
					if (!PrepareNestedValue(ElementValue, *SetProperty->ElementProp, nullptr, OutError))
					{
						return false;
					}
				}
				return true;
			}
			if (const FMapProperty* MapProperty = CastField<FMapProperty>(&Property))
			{
				const TSharedPtr<FJsonObject>* EntryValues = nullptr;
				if (!JsonValue->TryGetObject(EntryValues) || !EntryValues || !EntryValues->IsValid() || !MapProperty->ValueProp)
				{
					return true;
				}
				const bool bReferenceValues = IsReferenceProperty(*MapProperty->ValueProp);
				for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& EntryPair : (*EntryValues)->Values)
				{
					if (!EntryPair.Value.IsValid() || EntryPair.Value->IsNull())
					{
						if (!bReferenceValues)
						{
							OutError = FString::Printf(TEXT("does not accept null for its key %s"), *FString(*EntryPair.Key).Left(MaxNumQuotedCharacters));
							return false;
						}
						continue;
					}
					if (!PrepareNestedValue(EntryPair.Value, *MapProperty->ValueProp, nullptr, OutError))
					{
						return false;
					}
				}
				return true;
			}

			const FStructProperty* StructProperty = CastField<FStructProperty>(&Property);
			const TSharedPtr<FJsonObject>* MemberValues = nullptr;
			if (!StructProperty || !StructProperty->Struct || !JsonValue->TryGetObject(MemberValues) || !MemberValues || !MemberValues->IsValid())
			{
				return true;
			}

			// An instanced struct takes the members of the struct it holds, which _structType can replace.
			if (StructProperty->Struct == FInstancedStruct::StaticStruct())
			{
				FInstancedStruct* Instance = static_cast<FInstancedStruct*>(Value);
				const UScriptStruct* InnerStruct = nullptr;
				if (!ResolveInstancedStructType(**MemberValues, Instance, InnerStruct, OutError))
				{
					return false;
				}
				if (!InnerStruct)
				{
					// The converter drops the members of an instanced struct that holds no struct. An object without members keeps it empty.
					for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& MemberPair : (*MemberValues)->Values)
					{
						const TCHAR* MemberName = *MemberPair.Key;
						if (MemberName[0] != TEXT('_'))
						{
							OutError = FString::Printf(
								TEXT("holds no struct yet, so its member %s has nowhere to go. Add _structType with the path of the struct, such as /Script/Module.StructName"),
								*FString(MemberName).Left(MaxNumQuotedCharacters));
							return false;
						}
					}
					return true;
				}
				if (!InnerStruct->PropertyLink)
				{
					// A struct without members is often the base type of the structs the property is meant to hold.
					for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& MemberPair : (*MemberValues)->Values)
					{
						const TCHAR* MemberName = *MemberPair.Key;
						if (MemberName[0] != TEXT('_'))
						{
							OutError = FString::Printf(
								TEXT("holds the struct %s, which has no members, so its member %s has nowhere to go. Add _structType with the path of the struct that has this member, such as /Script/Module.StructName"),
								*InnerStruct->GetPathName(), *FString(MemberName).Left(MaxNumQuotedCharacters));
							return false;
						}
					}
					return true;
				}
				void* InnerValue = Instance && Instance->GetScriptStruct() == InnerStruct ? Instance->GetMutableMemory() : nullptr;
				return PrepareStructMembers(**MemberValues, *InnerStruct, InnerValue, true, OutError);
			}

			// Another struct without reflected members has its own JSON form that the converter checks.
			if (!StructProperty->Struct->PropertyLink)
			{
				return true;
			}
			return PrepareStructMembers(**MemberValues, *StructProperty->Struct, Value, false, OutError);
		}

		// The details panel clamps typed numbers to ClampMin and ClampMax, so script values get the same treatment.
		bool ClampNumericValue(const FProperty& Property, void* Value, double& OutRequestedValue, double& OutAppliedValue)
		{
			const FNumericProperty* NumericProperty = CastField<FNumericProperty>(&Property);
			if (!NumericProperty || NumericProperty->IsEnum() || Property.ArrayDim != 1)
			{
				return false;
			}
			const bool bHasMin = Property.HasMetaData(TEXT("ClampMin"));
			const bool bHasMax = Property.HasMetaData(TEXT("ClampMax"));
			if (!bHasMin && !bHasMax)
			{
				return false;
			}
			const double MinValue = bHasMin ? FCString::Atod(*Property.GetMetaData(TEXT("ClampMin"))) : 0.0;
			const double MaxValue = bHasMax ? FCString::Atod(*Property.GetMetaData(TEXT("ClampMax"))) : 0.0;
			if (NumericProperty->IsFloatingPoint())
			{
				const double RequestedNumber = NumericProperty->GetFloatingPointPropertyValue(Value);
				double Number = bHasMin ? FMath::Max(RequestedNumber, MinValue) : RequestedNumber;
				Number = bHasMax ? FMath::Min(Number, MaxValue) : Number;
				if (Number == RequestedNumber)
				{
					return false;
				}
				NumericProperty->SetFloatingPointPropertyValue(Value, Number);
				OutRequestedValue = RequestedNumber;
				OutAppliedValue = NumericProperty->GetFloatingPointPropertyValue(Value);

				// A bound a float cannot hold rounds back onto the requested value, which is then no clamp.
				return OutAppliedValue != RequestedNumber;
			}
			if (NumericProperty->IsInteger())
			{
				const int64 RequestedNumber = NumericProperty->GetSignedIntPropertyValue(Value);
				int64 Number = bHasMin ? FMath::Max(RequestedNumber, FMath::CeilToInt64(MinValue)) : RequestedNumber;
				Number = bHasMax ? FMath::Min(Number, FMath::FloorToInt64(MaxValue)) : Number;
				if (Number == RequestedNumber)
				{
					return false;
				}
				NumericProperty->SetIntPropertyValue(Value, Number);
				OutRequestedValue = static_cast<double>(RequestedNumber);
				OutAppliedValue = static_cast<double>(NumericProperty->GetSignedIntPropertyValue(Value));
				return true;
			}
			return false;
		}

		// The value names an enum property can take, or true and false for a bool. Empty for any other property.
		void GatherConditionValueNames(const FProperty& Property, TArray<FString>& OutValueNames)
		{
			OutValueNames.Reset();
			const UEnum* Enum = nullptr;
			if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(&Property))
			{
				Enum = EnumProperty->GetEnum();
			}
			else if (const FByteProperty* ByteProperty = CastField<FByteProperty>(&Property))
			{
				Enum = ByteProperty->Enum;
			}
			if (Enum)
			{
				const int32 NumNames = Enum->NumEnums() - (Enum->ContainsExistingMax() ? 1 : 0);
				OutValueNames.Reserve(NumNames);
				for (int32 EnumIndex = 0; EnumIndex < NumNames; ++EnumIndex)
				{
					if (!Enum->HasMetaData(TEXT("Hidden"), EnumIndex))
					{
						OutValueNames.Add(Enum->GetNameStringByIndex(EnumIndex));
					}
				}
			}
			else if (Property.IsA<FBoolProperty>())
			{
				OutValueNames.Add(TEXT("true"));
				OutValueNames.Add(TEXT("false"));
			}
		}

		// Says which value of which property an edit condition needs, for the plain forms the details panel meta uses: one property
		// compared with == joined by ||, with != joined by &&, or a bool with an optional !. Empty for any other condition.
		FString DescribeEditConditionNeeds(const UObject& Object, const FProperty& Property)
		{
			const FString Condition = Property.GetMetaData(TEXT("EditCondition")).TrimStartAndEnd();
			TArray<FString> Clauses;
			const bool bAnyOf = Condition.Contains(TEXT("||"));
			if (bAnyOf && Condition.Contains(TEXT("&&")))
			{
				return FString();
			}
			Condition.ParseIntoArray(Clauses, bAnyOf ? TEXT("||") : TEXT("&&"));
			FString ControllingName;
			TArray<FString> NamedValues;
			NamedValues.Reserve(Clauses.Num());
			bool bAllEqual = true;
			bool bAllNotEqual = true;
			for (const FString& Clause : Clauses)
			{
				FString Left;
				FString Right;
				const bool bIsEqual = Clause.Split(TEXT("=="), &Left, &Right);
				const bool bIsNotEqual = !bIsEqual && Clause.Split(TEXT("!="), &Left, &Right);
				if (!bIsEqual && !bIsNotEqual)
				{
					Left = Clause.TrimStartAndEnd();
					const bool bNegated = Left.StartsWith(TEXT("!"));
					Left.RightChopInline(bNegated ? 1 : 0, EAllowShrinking::No);
					Right = bNegated ? TEXT("false") : TEXT("true");
					bAllNotEqual = false;
				}
				else
				{
					bAllEqual &= bIsEqual;
					bAllNotEqual &= bIsNotEqual;
				}
				Left.TrimStartAndEndInline();
				Right.TrimStartAndEndInline();
				int32 ScopeIndex = INDEX_NONE;
				if (Right.FindLastChar(TEXT(':'), ScopeIndex))
				{
					Right.RightChopInline(ScopeIndex + 1, EAllowShrinking::No);
				}
				if (Left.IsEmpty() || Right.IsEmpty() || (!ControllingName.IsEmpty() && ControllingName != Left))
				{
					return FString();
				}
				ControllingName = Left;
				NamedValues.Add(Right);
			}
			if (ControllingName.IsEmpty() || (Clauses.Num() > 1 && !bAllEqual && !bAllNotEqual))
			{
				return FString();
			}
			const FProperty* ControllingProperty = Object.GetClass()->FindPropertyByName(FName(*ControllingName, FNAME_Find));
			if (!ControllingProperty)
			{
				return FString();
			}

			// A list of excluded values means every other value of the property passes.
			TArray<FString> AllowedValues;
			if (bAllNotEqual && Clauses.Num() > 0 && Condition.Contains(TEXT("!=")))
			{
				GatherConditionValueNames(*ControllingProperty, AllowedValues);
				AllowedValues.RemoveAll([&NamedValues](const FString& ValueName)
					{
						return NamedValues.Contains(ValueName);
					});
			}
			else
			{
				AllowedValues = MoveTemp(NamedValues);
			}
			if (AllowedValues.IsEmpty())
			{
				return FString();
			}
			const TSharedPtr<FJsonValue> CurrentValue = ExportPropertyToJson(ControllingProperty, &Object);
			const FString CurrentText = CurrentValue.IsValid() ? CurrentValue->AsString() : FString();
			const FNumericProperty* NumericProperty = CastField<FNumericProperty>(ControllingProperty);
			const bool bIsPlainValue = ControllingProperty->IsA<FBoolProperty>() || (NumericProperty && !NumericProperty->IsEnum());
			const FString SuggestedValue = bIsPlainValue ? AllowedValues[0] : FString::Printf(TEXT("\"%s\""), *AllowedValues[0]);
			return FString::Printf(TEXT("%s needs %s to be %s, and %s is %s once the values of this call are applied. Send \"%s\": %s in the same call"),
				*Property.GetName(), *ControllingName, *FString::Join(AllowedValues, TEXT(" or ")), *ControllingName,
				CurrentText.IsEmpty() ? TEXT("different") : *CurrentText, *ControllingName, *SuggestedValue);
		}

		// One property a JSON import changes, with the converted value and the value it replaces.
		struct FPropertyEdit
		{
			FProperty* Property = nullptr;
			void* NewValue = nullptr;
			void* PreviousValue = nullptr;
			bool bApplied = false;

			// The requested value is the value the property already has. It is only applied when another edit of the call changes it.
			bool bUnchanged = false;
		};

		// Owns the value buffers of the edits it holds.
		struct FPropertyEdits
		{
			FPropertyEdits() = default;
			FPropertyEdits(const FPropertyEdits&) = delete;
			FPropertyEdits& operator=(const FPropertyEdits&) = delete;

			~FPropertyEdits()
			{
				for (FPropertyEdit& Edit : Edits)
				{
					if (!Edit.Property)
					{
						continue;
					}
					if (Edit.NewValue)
					{
						Edit.Property->DestroyAndFreeValue(Edit.NewValue);
					}
					if (Edit.PreviousValue)
					{
						Edit.Property->DestroyAndFreeValue(Edit.PreviousValue);
					}
				}
			}

			TArray<FPropertyEdit> Edits;
		};

		// Whether two values of a property are equal, over every element of a fixed size array.
		bool ArePropertyValuesIdentical(const FProperty& Property, const void* First, const void* Second)
		{
			for (int32 ElementIndex = 0; ElementIndex < Property.ArrayDim; ++ElementIndex)
			{
				const SIZE_T ElementOffset = static_cast<SIZE_T>(Property.GetElementSize()) * static_cast<SIZE_T>(ElementIndex);
				if (!Property.Identical(static_cast<const uint8*>(First) + ElementOffset, static_cast<const uint8*>(Second) + ElementOffset))
				{
					return false;
				}
			}
			return true;
		}

		void ApplyPropertyValue(UObject& Object, FProperty& Property, const void* Value)
		{
			Object.PreEditChange(&Property);
			Property.CopyCompleteValue(Property.ContainerPtrToValuePtr<void>(&Object), Value);
			FPropertyChangedEvent ChangedEvent(&Property, EPropertyChangeType::ValueSet);
			Object.PostEditChangeProperty(ChangedEvent);
		}

		// Resolves the names, converts the values and keeps the properties whose value would change, in declaration order.
		// OutClampedValues, when set, receives every number that was brought into its range, also one that then changes nothing.
		bool PreparePropertyEdits(const UObject* Object, const FJsonObject& Values, EPropertyFlags RequiredFlags, FPropertyEdits& OutEdits, FString& OutError,
			TArray<FClampedPropertyValue>* OutClampedValues)
		{
			if (OutClampedValues)
			{
				OutClampedValues->Reset();
			}
			if (!IsValid(Object))
			{
				OutError = TEXT("the object to set properties on is null");
				return false;
			}
			const UClass* Class = Object->GetClass();

			TMap<const FProperty*, TSharedPtr<FJsonValue>> ValuesByProperty;
			ValuesByProperty.Reserve(Values.Values.Num());
			TArray<FString> UnknownNames;
			for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Values.Values)
			{
				// A name that was never registered cannot be a property, and looking it up must not register it.
				const FProperty* Property = Class->FindPropertyByName(FName(*Pair.Key, FNAME_Find));
				if (!IsScriptableProperty(Property, Object, RequiredFlags))
				{
					UnknownNames.Add(FString(*Pair.Key).Left(MaxNumQuotedCharacters));
					continue;
				}
				ValuesByProperty.Add(Property, Pair.Value);
			}
			if (!UnknownNames.IsEmpty())
			{
				TArray<FString> ValidNames;
				for (TFieldIterator<FProperty> PropertyIt(Class); PropertyIt; ++PropertyIt)
				{
					if (IsScriptableProperty(*PropertyIt, Object, RequiredFlags))
					{
						ValidNames.Add(PropertyIt->GetName());
					}
				}
				OutError = FString::Printf(TEXT("%s has no property named %s. Valid names: %s"), *Class->GetName(),
					*FString::Join(UnknownNames, TEXT(", ")), *FString::Join(ValidNames, TEXT(", ")));
				return false;
			}

			OutEdits.Edits.Reserve(ValuesByProperty.Num());
			FString ImportError;
			FString PathBuffer;
			const FJsonObjectConverter::CustomImportCallback ImportCallback = FJsonObjectConverter::CustomImportCallback::CreateLambda(
				[&ImportError](const TSharedPtr<FJsonValue>& JsonValue, FProperty* Property, void* Value)
				{
					return !ImportError.IsEmpty() || ImportScalarValue(JsonValue, Property, Value, ImportError);
				});
			for (TFieldIterator<FProperty> PropertyIt(Class); PropertyIt; ++PropertyIt)
			{
				FProperty* Property = *PropertyIt;
				const TSharedPtr<FJsonValue>* JsonValue = Property ? ValuesByProperty.Find(Property) : nullptr;
				if (!Property || !JsonValue)
				{
					continue;
				}
				const void* CurrentValue = Property->ContainerPtrToValuePtr<void>(Object);
				FPropertyEdit Edit;
				Edit.Property = Property;
				Edit.NewValue = Property->AllocateAndInitializeValue();
				Property->CopyCompleteValue(Edit.NewValue, CurrentValue);

				// The edit joins the list before it can fail, so its buffer is always released.
				FPropertyEdit& StoredEdit = OutEdits.Edits.Add_GetRef(Edit);

				// The placeholder of a secret stands for the value the property has, whatever its type, so it changes nothing.
				if (IsSecretProperty(Property) && JsonValue->IsValid() && (*JsonValue)->Type == EJson::String && (*JsonValue)->AsString() == RedactedValueText)
				{
					StoredEdit.bUnchanged = true;
					continue;
				}
				ImportError.Reset();
				FText FailReason;
				const bool bConverted = PrepareNestedValue(*JsonValue, *Property, StoredEdit.NewValue, ImportError)
					&& FJsonObjectConverter::JsonValueToUProperty(*JsonValue, Property, StoredEdit.NewValue, 0, 0, false, &FailReason, &ImportCallback);
				if (!ImportError.IsEmpty() || !bConverted)
				{
					// The reason the converter gives can quote the value, which a secret must never have done to it.
					const FString ConverterReason = IsSecretProperty(Property) ? FString() : FailReason.ToString();
					OutError = FString::Printf(TEXT("%s %s"), *Property->GetName(),
						ImportError.IsEmpty() ? *FString::Printf(TEXT("could not be set. %s"), *ConverterReason) : *ImportError);
					return false;
				}
				PathBuffer.Reset();
				PathBuffer.Append(Property->GetName());
				ClampNestedValues(*Property, StoredEdit.NewValue, PathBuffer, OutClampedValues);
				if (ArePropertyValuesIdentical(*Property, StoredEdit.NewValue, CurrentValue))
				{
					StoredEdit.bUnchanged = true;
					continue;
				}
				if (Property->HasAnyPropertyFlags(CPF_EditConst))
				{
					OutError = FString::Printf(TEXT("%s is read only"), *Property->GetName());
					return false;
				}
			}
			return true;
		}
	}

	namespace Private
	{
		// The sub sections that lead from Root down to Target, outermost first. False when Target does not play below Root.
		bool FindSubSectionPath(const UMovieSceneSequence& Root, const UMovieSceneSequence& Target, int32 Depth, TArray<UMovieSceneSubSection*>& OutPath)
		{
			const UMovieScene* MovieScene = Root.GetMovieScene();
			if (!MovieScene || Depth >= MaxSubSequenceDepth)
			{
				return false;
			}
			for (UMovieSceneTrack* Track : MovieScene->GetTracks())
			{
				const UMovieSceneSubTrack* SubTrack = Cast<UMovieSceneSubTrack>(Track);
				if (!SubTrack)
				{
					continue;
				}
				for (UMovieSceneSection* TrackSection : SubTrack->GetAllSections())
				{
					UMovieSceneSubSection* SubSection = Cast<UMovieSceneSubSection>(TrackSection);
					const UMovieSceneSequence* SubSequence = SubSection ? SubSection->GetSequence() : nullptr;
					if (!SubSection || !SubSequence)
					{
						continue;
					}
					OutPath.Add(SubSection);
					if (SubSequence == &Target || FindSubSectionPath(*SubSequence, Target, Depth + 1, OutPath))
					{
						return true;
					}
					OutPath.Pop(EAllowShrinking::No);
				}
			}
			return false;
		}

		// Focuses Target inside the root sequence the Sequencer has open, along the sub sections that lead down to it.
		bool FocusSubSequence(ISequencer& Sequencer, TConstArrayView<UMovieSceneSubSection*> SubSections, const ULevelSequence& Target)
		{
			Sequencer.PopToSequenceInstance(MovieSceneSequenceID::Root);
			for (UMovieSceneSubSection* SubSection : SubSections)
			{
				if (SubSection)
				{
					Sequencer.FocusSequenceInstance(*SubSection);
				}
			}
			return Sequencer.GetFocusedMovieSceneSequence() == &Target;
		}

		// A generation is bound to the sequence the Sequencer shows, so showing another one would end it without a result.
		// bOpensSequence says whether NewSequence replaces the open sequence or only takes the focus inside the open Sequencer.
		bool CanShowSequence(const ULevelSequence* OpenSequence, const ULevelSequence& NewSequence, bool bOpensSequence, FString& OutError)
		{
			const FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
			if (!OpenSequence || !Manager || !Manager->IsBusy())
			{
				return true;
			}
			TArray<UAnimGenOfflineGeneratorSection*> BusySections;
			Manager->GetQueuedSections(BusySections);
			const UAnimGenOfflineGeneratorSection* ActiveSection = Manager->GetActiveSection();
			bool bEndsGeneration = ActiveSection && Manager->IsRequestCurrent(ActiveSection) && FindLevelSequence(ActiveSection) != &NewSequence;
			const ULevelSequence* GeneratingSequence = bEndsGeneration ? FindLevelSequence(ActiveSection) : nullptr;
			for (const UAnimGenOfflineGeneratorSection* BusySection : BusySections)
			{
				if (BusySection && FindLevelSequence(BusySection) != &NewSequence)
				{
					bEndsGeneration = true;
					GeneratingSequence = GeneratingSequence ? GeneratingSequence : FindLevelSequence(BusySection);
				}
			}
			if (bEndsGeneration)
			{
				OutError = FString::Printf(
					TEXT("the level sequence %s is generating animations, and %s %s in Sequencer would end them without a result. Wait until GetGenerationStatus reports idle, or call CancelGeneration first"),
					*GetPathNameSafe(GeneratingSequence ? GeneratingSequence : OpenSequence), bOpensSequence ? TEXT("opening") : TEXT("moving the focus to"),
					*NewSequence.GetPathName());
				return false;
			}
			return true;
		}
	}

	void RaiseScriptError(const FString& Message)
	{
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(Message);
		}
		else
		{
			FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Error);
		}
	}

	void RaiseScriptError(const TCHAR* FunctionName, const FString& Message)
	{
		const TCHAR* ReportedName = Private::ScopedScriptFunctionName ? Private::ScopedScriptFunctionName : FunctionName;
		RaiseScriptError(FString::Printf(TEXT("%s: %s"), ReportedName ? ReportedName : TEXT(""), *Message));
	}

	FScopedScriptFunctionName::FScopedScriptFunctionName(const TCHAR* InFunctionName)
	{
		if (InFunctionName && !Private::ScopedScriptFunctionName)
		{
			Private::ScopedScriptFunctionName = InFunctionName;
			bPushed = true;
		}
	}

	FScopedScriptFunctionName::~FScopedScriptFunctionName()
	{
		if (bPushed)
		{
			Private::ScopedScriptFunctionName = nullptr;
		}
	}

	FString MakeNoGeneratedAnimationError()
	{
		return TEXT("the section has no generated animation. Call GenerateAnimationsAsync with the section first, has_animation in GetGenerationStatus tells whether one exists");
	}

	void SetJsonFrameRange(FJsonObject& Json, double StartFrame, double LastFrame, double EndFrameExclusive, bool bEndFrameIsExclusive)
	{
		Json.SetNumberField(TEXT("start_frame"), StartFrame);
		Json.SetNumberField(TEXT("end_frame"), bEndFrameIsExclusive ? EndFrameExclusive : LastFrame);
		Json.SetNumberField(TEXT("last_frame"), LastFrame);
		Json.SetNumberField(TEXT("end_frame_exclusive"), EndFrameExclusive);
	}

	FScopedLogCapture::FScopedLogCapture(FName InCategory)
		: Category(InCategory)
	{
		if (GLog)
		{
			GLog->AddOutputDevice(this);
		}
	}

	FScopedLogCapture::~FScopedLogCapture()
	{
		if (GLog)
		{
			GLog->RemoveOutputDevice(this);
		}
	}

	void FScopedLogCapture::Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& MessageCategory)
	{
		if (!Message)
		{
			return;
		}
		FString Line;
		const int32 VerbosityLevel = Verbosity & ELogVerbosity::VerbosityMask;
		if (FCString::Strncmp(Message, Private::ClosedDialogPrefix, FCString::Strlen(Private::ClosedDialogPrefix)) == 0)
		{
			const TCHAR* DialogText = FCString::Strstr(Message, Private::ClosedDialogTextMarker);
			Line = DialogText ? DialogText + FCString::Strlen(Private::ClosedDialogTextMarker) : Message;
		}
		else if (VerbosityLevel != ELogVerbosity::NoLogging && VerbosityLevel <= ELogVerbosity::Warning
			&& (Category.IsNone() || Category == MessageCategory))
		{
			Line = Message;
		}
		Line.TrimStartAndEndInline();
		if (Line.IsEmpty())
		{
			return;
		}
		const FScopeLock Lock(&LinesLock);
		if (Lines.Contains(Line))
		{
			return;
		}

		// The newest lines say why something failed, so a full capture lets go of its oldest line.
		if (Lines.Num() >= Private::MaxNumCapturedLogLines)
		{
			Lines.RemoveAt(0, EAllowShrinking::No);
		}
		Lines.Add(MoveTemp(Line));
	}

	FString FScopedLogCapture::GetSummary(int32 MaxNumLines) const
	{
		const FScopeLock Lock(&LinesLock);
		const int32 NumLines = FMath::Min(Lines.Num(), FMath::Max(MaxNumLines, 0));
		FString Summary;
		for (int32 LineIndex = Lines.Num() - NumLines; LineIndex < Lines.Num(); ++LineIndex)
		{
			if (!Summary.IsEmpty())
			{
				Summary.Append(TEXT(" "));
			}
			Summary.Append(Lines[LineIndex]);
		}
		return Summary;
	}

	ULevelSequence* FindLevelSequence(const UMovieSceneSection* Section)
	{
		return Section ? Section->GetTypedOuter<ULevelSequence>() : nullptr;
	}

	UMovieScene* FindMovieScene(const UMovieSceneSection* Section)
	{
		return Section ? Section->GetTypedOuter<UMovieScene>() : nullptr;
	}

	bool ValidateGeneratorSection(const UAnimGenOfflineGeneratorSection* Section, FString& OutError)
	{
		if (!Section)
		{
			OutError = TEXT("the section is null. Pass a Generated Animation section, such as the one AddCharacter returns");
			return false;
		}
		if (!IsValid(Section))
		{
			OutError = TEXT("the section was deleted");
			return false;
		}
		const UMovieSceneTrack* Track = Section->GetTypedOuter<UMovieSceneTrack>();
		if (!Track || !Track->HasSection(*Section))
		{
			OutError = TEXT("the section is no longer on a track, it was removed from its sequence");
			return false;
		}
		const UMovieScene* MovieScene = FindMovieScene(Section);
		if (!FindLevelSequence(Section) || !MovieScene)
		{
			OutError = TEXT("the section does not belong to a level sequence");
			return false;
		}

		// A removed track keeps its sections and its outer for undo, but neither a binding nor the movie scene lists it any more.
		FGuid TrackBinding;
		if (!MovieScene->FindTrackBinding(*Track, TrackBinding) && !MovieScene->GetTracks().Contains(Track))
		{
			OutError = TEXT("the section is no longer part of its level sequence, its character or track was removed. GetGeneratedAnimationSections lists the sections the sequence holds");
			return false;
		}
		return true;
	}

	TSharedPtr<ISequencer> OpenSequencer(ULevelSequence* Sequence, FString& OutError)
	{
		if (!IsValid(Sequence))
		{
			OutError = TEXT("the level sequence is null. Pass a level sequence asset, for example one loaded with unreal.load_asset");
			return nullptr;
		}
		if (!Sequence->GetMovieScene())
		{
			OutError = FString::Printf(TEXT("the level sequence %s has no movie scene"), *Sequence->GetPathName());
			return nullptr;
		}
		if (!GEditor || !FSlateApplication::IsInitialized())
		{
			OutError = TEXT("the level editor Sequencer is only available in an editor with a user interface");
			return nullptr;
		}

		// Opening a sequence can report a problem in a message box, which a script must never open.
		const TGuardValue<bool> UnattendedGuard(GIsRunningUnattendedScript, true);

		// A sequence the Sequencer already shows is used as it is, also when it is a sub sequence of the open root sequence.
		const TSharedPtr<ISequencer> OpenedSequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
		const ULevelSequence* RootSequence = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence();
		if (OpenedSequencer.IsValid() && OpenedSequencer->GetFocusedMovieSceneSequence() == Sequence)
		{
			return OpenedSequencer;
		}
		const bool bOpenSequence = RootSequence != Sequence;
		TArray<UMovieSceneSubSection*> SubSections;
		if (bOpenSequence && OpenedSequencer.IsValid() && RootSequence && Private::FindSubSectionPath(*RootSequence, *Sequence, 0, SubSections))
		{
			// The sequence plays inside the open root sequence, so it only takes the focus. That also ends what generates elsewhere.
			if (!Private::CanShowSequence(RootSequence, *Sequence, false, OutError))
			{
				return nullptr;
			}
			if (Private::FocusSubSequence(*OpenedSequencer, SubSections, *Sequence))
			{
				return OpenedSequencer;
			}
		}
		if (bOpenSequence)
		{
			if (!Private::CanShowSequence(RootSequence, *Sequence, true, OutError))
			{
				return nullptr;
			}
			ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Sequence);
		}
		const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() == Sequence
			? FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer()
			: nullptr;
		if (!Sequencer.IsValid())
		{
			OutError = FString::Printf(TEXT("the level sequence %s could not be opened in the level editor Sequencer"), *Sequence->GetPathName());
			return nullptr;
		}
		if (Sequencer->GetFocusedMovieSceneSequence() != Sequence)
		{
			// The focus sits on a sub sequence. Going back up to the root ends what that sub sequence generates.
			if (!Private::CanShowSequence(Sequence, *Sequence, false, OutError))
			{
				return nullptr;
			}
			Sequencer->PopToSequenceInstance(MovieSceneSequenceID::Root);
		}
		if (Sequencer->GetFocusedMovieSceneSequence() != Sequence)
		{
			OutError = FString::Printf(TEXT("the level editor Sequencer could not focus the level sequence %s"), *Sequence->GetPathName());
			return nullptr;
		}
		if (bOpenSequence)
		{
			// A freshly opened Sequencer spawns its spawnables on the first evaluation.
			Sequencer->ForceEvaluate();
		}
		return Sequencer;
	}

	void RequestSelectionSyncOutsideTransaction(ISequencer& Sequencer)
	{
		// Requests of one tick are joined, so one made here keeps a later one from extending a transaction.
		if (GUndo != nullptr)
		{
			return;
		}
		const TSharedPtr<UE::Sequencer::FSequencerEditorViewModel> ViewModel = Sequencer.GetViewModel();
		if (!ViewModel.IsValid())
		{
			return;
		}
		UE::Sequencer::FCurveEditorExtension* CurveEditorExtension = ViewModel->CastDynamic<UE::Sequencer::FCurveEditorExtension>();
		if (CurveEditorExtension)
		{
			CurveEditorExtension->RequestSyncSelection();
		}
	}

	TSharedPtr<ISequencer> OpenSequencerForSection(const UAnimGenOfflineGeneratorSection* Section, FString& OutError)
	{
		if (!ValidateGeneratorSection(Section, OutError))
		{
			return nullptr;
		}
		return OpenSequencer(FindLevelSequence(Section), OutError);
	}

	void FindGeneratorSections(const UMovieSceneSequence* Sequence, TArray<UAnimGenOfflineGeneratorSection*>& OutSections)
	{
		OutSections.Reset();
		const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (!MovieScene)
		{
			return;
		}
		for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
		{
			for (const UMovieSceneTrack* Track : Binding.GetTracks())
			{
				if (!Track || (!Track->IsA<UAnimGenOfflineGeneratorTrack>() && !Track->IsA<UMovieSceneAnimationMixerTrack>()))
				{
					continue;
				}
				for (UMovieSceneSection* Section : Track->GetAllSections())
				{
					if (UAnimGenOfflineGeneratorSection* GeneratorSection = Cast<UAnimGenOfflineGeneratorSection>(Section))
					{
						OutSections.Add(GeneratorSection);
					}
				}
			}
		}

		// Bindings are kept in guid order. A new track takes the next free number of its class, so within an editor session track
		// names give the order characters were added in. A reload can reuse a gap. Sections of a track follow by start.
		Algo::StableSort(OutSections, [](const UAnimGenOfflineGeneratorSection* First, const UAnimGenOfflineGeneratorSection* Second)
			{
				const UMovieSceneTrack* FirstTrack = First ? First->GetTypedOuter<UMovieSceneTrack>() : nullptr;
				const UMovieSceneTrack* SecondTrack = Second ? Second->GetTypedOuter<UMovieSceneTrack>() : nullptr;
				if (!FirstTrack || !SecondTrack || !First || !Second)
				{
					return FirstTrack != nullptr && SecondTrack == nullptr;
				}
				if (FirstTrack != SecondTrack)
				{
					const FName FirstName = FirstTrack->GetFName();
					const FName SecondName = SecondTrack->GetFName();
					if (FirstName.GetNumber() != SecondName.GetNumber())
					{
						return FirstName.GetNumber() < SecondName.GetNumber();
					}
					return FirstName.LexicalLess(SecondName);
				}
				const bool bFirstHasStart = First->HasStartFrame();
				const bool bSecondHasStart = Second->HasStartFrame();
				if (bFirstHasStart != bSecondHasStart)
				{
					return !bFirstHasStart;
				}
				return bFirstHasStart && First->GetInclusiveStartFrame() < Second->GetInclusiveStartFrame();
			});
	}

	bool DisplayFrameToTick(const UMovieScene* MovieScene, int32 DisplayFrame, FFrameNumber& OutTick, FString& OutError)
	{
		if (!MovieScene)
		{
			OutError = TEXT("the frame cannot be converted because there is no movie scene");
			return false;
		}
		const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
		const FFrameRate TickResolution = MovieScene->GetTickResolution();
		const double Tick = DisplayRate.AsSeconds(FFrameTime(DisplayFrame)) * TickResolution.AsDecimal();
		if (Tick < static_cast<double>(MIN_int32) || Tick > static_cast<double>(MAX_int32))
		{
			OutError = FString::Printf(TEXT("frame %d is outside the frame range the sequence supports"), DisplayFrame);
			return false;
		}
		OutTick = FFrameRate::TransformTime(FFrameTime(DisplayFrame), DisplayRate, TickResolution).FloorToFrame();
		return true;
	}

	bool DisplayFrameToTick(const UMovieSceneSequence* Sequence, int32 DisplayFrame, FFrameNumber& OutTick, FString& OutError)
	{
		return DisplayFrameToTick(Sequence ? Sequence->GetMovieScene() : nullptr, DisplayFrame, OutTick, OutError);
	}

	bool DisplayFrameToTick(const UMovieSceneSection* Section, int32 DisplayFrame, FFrameNumber& OutTick, FString& OutError)
	{
		return DisplayFrameToTick(FindMovieScene(Section), DisplayFrame, OutTick, OutError);
	}

	bool DisplayFramesToTicks(const UMovieScene* MovieScene, TConstArrayView<int32> DisplayFrames, TArray<FFrameNumber>& OutTicks, FString& OutError)
	{
		OutTicks.Reset(DisplayFrames.Num());
		for (const int32 DisplayFrame : DisplayFrames)
		{
			FFrameNumber Tick;
			if (!DisplayFrameToTick(MovieScene, DisplayFrame, Tick, OutError))
			{
				return false;
			}
			OutTicks.Add(Tick);
		}
		return true;
	}

	int32 TickToDisplayFrame(const UMovieScene* MovieScene, FFrameNumber Tick)
	{
		if (!MovieScene)
		{
			return 0;
		}
		return FFrameRate::TransformTime(FFrameTime(Tick), MovieScene->GetTickResolution(), MovieScene->GetDisplayRate()).RoundToFrame().Value;
	}

	int32 TickToDisplayFrame(const UMovieSceneSequence* Sequence, FFrameNumber Tick)
	{
		return TickToDisplayFrame(Sequence ? Sequence->GetMovieScene() : nullptr, Tick);
	}

	int32 TickToDisplayFrame(const UMovieSceneSection* Section, FFrameNumber Tick)
	{
		return TickToDisplayFrame(FindMovieScene(Section), Tick);
	}

	FString GetObjectPathString(const UObject* Object)
	{
		return Object ? Object->GetPathName() : FString();
	}

	TSharedRef<FJsonValue> MakeJsonObjectPath(const UObject* Object)
	{
		if (!Object)
		{
			return MakeShared<FJsonValueNull>();
		}
		return MakeShared<FJsonValueString>(Object->GetPathName());
	}

	FString GetActorLabelWithoutWriting(const AActor& Actor)
	{
		const FString& Label = Actor.GetActorLabel(false);
		return Label.IsEmpty() ? Actor.GetDefaultActorLabel() : Label;
	}

	TSharedRef<FJsonObject> MakeJsonVector(const FVector& Vector)
	{
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("x"), Vector.X);
		Object->SetNumberField(TEXT("y"), Vector.Y);
		Object->SetNumberField(TEXT("z"), Vector.Z);
		return Object;
	}

	TSharedRef<FJsonObject> MakeJsonRotator(const FRotator& Rotator)
	{
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("pitch"), Rotator.Pitch);
		Object->SetNumberField(TEXT("yaw"), Rotator.Yaw);
		Object->SetNumberField(TEXT("roll"), Rotator.Roll);
		return Object;
	}

	TSharedRef<FJsonObject> MakeJsonTransform(const FTransform& Transform, bool bIncludeScale)
	{
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetObjectField(TEXT("location"), MakeJsonVector(Transform.GetLocation()));
		Object->SetObjectField(TEXT("rotation"), MakeJsonRotator(Transform.Rotator()));
		if (bIncludeScale)
		{
			Object->SetObjectField(TEXT("scale"), MakeJsonVector(Transform.GetScale3D()));
		}
		return Object;
	}

	TArray<TSharedPtr<FJsonValue>> MakeJsonIntArray(TConstArrayView<int32> Values)
	{
		TArray<TSharedPtr<FJsonValue>> JsonValues;
		JsonValues.Reserve(Values.Num());
		for (const int32 Value : Values)
		{
			JsonValues.Add(MakeShared<FJsonValueNumber>(Value));
		}
		return JsonValues;
	}

	TArray<TSharedPtr<FJsonValue>> MakeJsonNameArray(TConstArrayView<FName> Names)
	{
		TArray<TSharedPtr<FJsonValue>> JsonValues;
		JsonValues.Reserve(Names.Num());
		for (const FName& Name : Names)
		{
			JsonValues.Add(MakeShared<FJsonValueString>(Name.ToString()));
		}
		return JsonValues;
	}

	TArray<TSharedPtr<FJsonValue>> MakeJsonStringArray(TConstArrayView<FString> Strings)
	{
		TArray<TSharedPtr<FJsonValue>> JsonValues;
		JsonValues.Reserve(Strings.Num());
		for (const FString& String : Strings)
		{
			JsonValues.Add(MakeShared<FJsonValueString>(String));
		}
		return JsonValues;
	}

	TArray<TSharedPtr<FJsonValue>> MakeJsonFrameArray(const UMovieScene* MovieScene, TConstArrayView<FFrameNumber> Ticks)
	{
		TArray<TSharedPtr<FJsonValue>> JsonValues;
		JsonValues.Reserve(Ticks.Num());
		for (const FFrameNumber& Tick : Ticks)
		{
			JsonValues.Add(MakeShared<FJsonValueNumber>(TickToDisplayFrame(MovieScene, Tick)));
		}
		return JsonValues;
	}

	FString JsonToString(const TSharedRef<FJsonObject>& Object)
	{
		FString Text;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
		FJsonSerializer::Serialize(Object, Writer);
		return Text;
	}

	TSharedPtr<FJsonObject> ParseJsonObject(const FString& JsonText, FString& OutError)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(JsonText);
		if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
		{
			OutError = FString::Printf(TEXT("the text is not a JSON object such as {\"Name\": value}. %s"), *Reader->GetErrorMessage());
			return nullptr;
		}
		return Object;
	}

	bool IsScriptableProperty(const FProperty* Property, const UObject* Object, EPropertyFlags RequiredFlags)
	{
		if (!Property || !Object || !Property->HasAllPropertyFlags(RequiredFlags) || Property->HasAnyPropertyFlags(CPF_Deprecated))
		{
			return false;
		}
		return Object->IsTemplate() || !Property->HasAnyPropertyFlags(CPF_DisableEditOnInstance);
	}

	bool IsPropertyEditable(const FProperty* Property, const UObject* Object)
	{
		if (!Property || !Object)
		{
			return false;
		}
		if (!Property->HasMetaData(TEXT("EditCondition")))
		{
			return true;
		}

		// A condition such as CanEdit() or !IsLocked() calls a bool UFUNCTION, which the evaluator below does not run.
		FString Condition = Property->GetMetaData(TEXT("EditCondition")).TrimStartAndEnd();
		const bool bNegated = Condition.RemoveFromStart(TEXT("!"));
		if (Condition.RemoveFromEnd(TEXT("()")))
		{
			Condition.TrimStartAndEndInline();
			UFunction* Function = Object->FindFunction(FName(*Condition));
			const FBoolProperty* ReturnProperty = Function ? CastField<FBoolProperty>(Function->GetReturnProperty()) : nullptr;
			if (!Function || !ReturnProperty || Function->NumParms != 1)
			{
				return true;
			}
			TArray<uint8, TInlineAllocator<16>> Parameters;
			Parameters.SetNumZeroed(Function->ParmsSize);
			const_cast<UObject*>(Object)->ProcessEvent(Function, Parameters.GetData());
			const bool bResult = ReturnProperty->GetPropertyValue_InContainer(Parameters.GetData());
			return bNegated ? !bResult : bResult;
		}

		PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
		return EditConditionEvaluator::IsPropertyEditable(Property, Object->GetClass(), Object);
		PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS
	}

	TSharedPtr<FJsonValue> ExportPropertyToJson(const FProperty* Property, const UObject* Object)
	{
		if (!Property || !Object)
		{
			return MakeShared<FJsonValueNull>();
		}
		if (Private::IsSecretProperty(Property))
		{
			return Private::MakeRedactedValue(*Property, Property->ContainerPtrToValuePtr<void>(Object));
		}
		const FJsonObjectConverter::CustomExportCallback ExportCallback =
			FJsonObjectConverter::CustomExportCallback::CreateStatic(&Private::ExportObjectReference);
		const TSharedPtr<FJsonValue> Value = FJsonObjectConverter::UPropertyToJsonValue(const_cast<FProperty*>(Property),
			Property->ContainerPtrToValuePtr<void>(Object), 0, 0, &ExportCallback, nullptr, EJsonObjectConversionFlags::SkipStandardizeCase);
		if (!Value.IsValid())
		{
			return MakeShared<FJsonValueNull>();
		}
		return Value;
	}

	TSharedRef<FJsonObject> DescribePropertyToJson(const FProperty* Property, const UObject* Object)
	{
		const TSharedRef<FJsonObject> Description = MakeShared<FJsonObject>();
		if (!Property || !Object)
		{
			return Description;
		}
		FString ExtendedType;
		const FString Type = Property->GetCPPType(&ExtendedType);
		Description->SetStringField(TEXT("display_name"), Property->GetDisplayNameText().ToString());
		Description->SetStringField(TEXT("type"), Type + ExtendedType);
		Description->SetStringField(TEXT("category"), Property->GetMetaData(TEXT("Category")));
		Description->SetStringField(TEXT("tooltip"), Property->GetToolTipText().ToString());
		Description->SetBoolField(TEXT("read_only"), Property->HasAnyPropertyFlags(CPF_EditConst));
		Description->SetBoolField(TEXT("editable"), !Property->HasAnyPropertyFlags(CPF_EditConst) && IsPropertyEditable(Property, Object));
		if (Private::IsSecretProperty(Property))
		{
			Description->SetBoolField(TEXT("is_secret"), true);
		}
		if (Property->HasMetaData(TEXT("EditCondition")))
		{
			Description->SetStringField(TEXT("edit_condition"), Property->GetMetaData(TEXT("EditCondition")));
		}
		const FNumericProperty* UnderlyingProperty = nullptr;
		if (const UEnum* Enum = Private::GetPropertyEnum(Property, UnderlyingProperty))
		{
			TArray<FString> ValueNames;
			Private::GetEnumValueNames(*Enum, ValueNames);
			Description->SetArrayField(TEXT("enum_values"), MakeJsonStringArray(ValueNames));
		}
		if (Property->HasMetaData(TEXT("ClampMin")))
		{
			Description->SetNumberField(TEXT("clamp_min"), FCString::Atod(*Property->GetMetaData(TEXT("ClampMin"))));
		}
		if (Property->HasMetaData(TEXT("ClampMax")))
		{
			Description->SetNumberField(TEXT("clamp_max"), FCString::Atod(*Property->GetMetaData(TEXT("ClampMax"))));
		}
		if (const FClassProperty* ClassProperty = CastField<FClassProperty>(Property))
		{
			Description->SetStringField(TEXT("object_class"), GetObjectPathString(ClassProperty->MetaClass));
		}
		else if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
		{
			Description->SetStringField(TEXT("object_class"), GetObjectPathString(ObjectProperty->PropertyClass));
		}
		return Description;
	}

	TSharedRef<FJsonObject> ExportPropertiesToJson(const UObject* Object, EPropertyFlags RequiredFlags)
	{
		const TSharedRef<FJsonObject> Values = MakeShared<FJsonObject>();
		if (!Object)
		{
			return Values;
		}
		for (TFieldIterator<FProperty> PropertyIt(Object->GetClass()); PropertyIt; ++PropertyIt)
		{
			if (IsScriptableProperty(*PropertyIt, Object, RequiredFlags))
			{
				Values->SetField(PropertyIt->GetName(), ExportPropertyToJson(*PropertyIt, Object));
			}
		}
		return Values;
	}

	TSharedRef<FJsonObject> DescribePropertiesToJson(const UObject* Object, EPropertyFlags RequiredFlags)
	{
		const TSharedRef<FJsonObject> Descriptions = MakeShared<FJsonObject>();
		if (!Object)
		{
			return Descriptions;
		}
		for (TFieldIterator<FProperty> PropertyIt(Object->GetClass()); PropertyIt; ++PropertyIt)
		{
			if (IsScriptableProperty(*PropertyIt, Object, RequiredFlags))
			{
				Descriptions->SetObjectField(PropertyIt->GetName(), DescribePropertyToJson(*PropertyIt, Object));
			}
		}
		return Descriptions;
	}

	TArray<TSharedPtr<FJsonValue>> MakeClampedValuesJson(TConstArrayView<FClampedPropertyValue> ClampedValues)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		Values.Reserve(ClampedValues.Num());
		for (const FClampedPropertyValue& Clamped : ClampedValues)
		{
			const TSharedRef<FJsonObject> ClampedJson = MakeShared<FJsonObject>();
			ClampedJson->SetStringField(TEXT("property"), Clamped.PropertyPath);
			ClampedJson->SetNumberField(TEXT("requested"), Clamped.RequestedValue);
			ClampedJson->SetNumberField(TEXT("applied"), Clamped.AppliedValue);
			Values.Add(MakeShared<FJsonValueObject>(ClampedJson));
		}
		return Values;
	}

	bool ValidatePropertiesJson(const UObject* Object, const FJsonObject& Values, FString& OutError, EPropertyFlags RequiredFlags,
		TArray<FName>* OutChangedProperties, TArray<FClampedPropertyValue>* OutClampedValues)
	{
		if (OutChangedProperties)
		{
			OutChangedProperties->Reset();
		}
		Private::FPropertyEdits Edits;
		if (!Private::PreparePropertyEdits(Object, Values, RequiredFlags, Edits, OutError, OutClampedValues))
		{
			return false;
		}
		if (OutChangedProperties)
		{
			for (const Private::FPropertyEdit& Edit : Edits.Edits)
			{
				if (Edit.Property && !Edit.bUnchanged)
				{
					OutChangedProperties->Add(Edit.Property->GetFName());
				}
			}
		}
		return true;
	}

	bool ImportPropertiesFromJson(UObject* Object, const FJsonObject& Values, const FText& TransactionText, FString& OutError,
		EPropertyFlags RequiredFlags, TArray<FName>* OutChangedProperties, TArray<FClampedPropertyValue>* OutClampedValues)
	{
		if (OutChangedProperties)
		{
			OutChangedProperties->Reset();
		}
		Private::FPropertyEdits Edits;
		if (!Private::PreparePropertyEdits(Object, Values, RequiredFlags, Edits, OutError, OutClampedValues) || !Object)
		{
			return false;
		}
		OutError.Reset();
		int32 NumChangedEdits = 0;
		for (const Private::FPropertyEdit& Edit : Edits.Edits)
		{
			NumChangedEdits += Edit.bUnchanged ? 0 : 1;
		}
		if (NumChangedEdits == 0)
		{
			return true;
		}

		// Canceling a transaction the caller opened would throw away the undo record of the caller.
		const bool bJoinedTransaction = GEditor != nullptr && GEditor->IsTransactionActive();
		TOptional<FScopedTransaction> Transaction;
		if (!TransactionText.IsEmpty())
		{
			Transaction.Emplace(TransactionText);
			Object->Modify();
		}

		// The values without an edit condition go first, whatever the order of declaration, because they are what conditions read.
		// Each further pass applies the values whose condition passes by now, which can unlock others for the next pass.
		TArray<int32> AppliedEditIndices;
		AppliedEditIndices.Reserve(Edits.Edits.Num());
		bool bConditionalPass = false;
		bool bAppliedAny = true;
		while (bAppliedAny && AppliedEditIndices.Num() < NumChangedEdits)
		{
			bAppliedAny = !bConditionalPass;
			for (int32 EditIndex = 0; EditIndex < Edits.Edits.Num(); ++EditIndex)
			{
				Private::FPropertyEdit& Edit = Edits.Edits[EditIndex];
				if (Edit.bApplied || Edit.bUnchanged || !Edit.Property)
				{
					continue;
				}
				const bool bHasCondition = Edit.Property->HasMetaData(TEXT("EditCondition"));
				if (bHasCondition != bConditionalPass || (bHasCondition && !IsPropertyEditable(Edit.Property, Object)))
				{
					continue;
				}
				Edit.PreviousValue = Edit.Property->AllocateAndInitializeValue();
				Edit.Property->CopyCompleteValue(Edit.PreviousValue, Edit.Property->ContainerPtrToValuePtr<void>(Object));
				Private::ApplyPropertyValue(*Object, *Edit.Property, Edit.NewValue);
				Edit.bApplied = true;
				bAppliedAny = true;
				AppliedEditIndices.Add(EditIndex);
			}
			bConditionalPass = true;
		}

		// Applying one value can make the object reset another, also one that was left out because it already had the requested value.
		const bool bAppliedEveryChange = AppliedEditIndices.Num() == NumChangedEdits;
		for (int32 EditIndex = 0; EditIndex < Edits.Edits.Num() && bAppliedEveryChange; ++EditIndex)
		{
			Private::FPropertyEdit& Edit = Edits.Edits[EditIndex];
			if (!Edit.Property || Private::ArePropertyValuesIdentical(*Edit.Property, Edit.NewValue, Edit.Property->ContainerPtrToValuePtr<void>(Object))
				|| !IsPropertyEditable(Edit.Property, Object))
			{
				continue;
			}
			if (!Edit.PreviousValue)
			{
				Edit.PreviousValue = Edit.Property->AllocateAndInitializeValue();
				Edit.Property->CopyCompleteValue(Edit.PreviousValue, Edit.NewValue);
				AppliedEditIndices.Add(EditIndex);
			}
			Private::ApplyPropertyValue(*Object, *Edit.Property, Edit.NewValue);
		}

		// A value only stands when its condition holds with every value of the call in place, so the result does not depend on the order.
		for (const Private::FPropertyEdit& Edit : Edits.Edits)
		{
			if (!Edit.Property || Edit.bUnchanged || !Edit.Property->HasMetaData(TEXT("EditCondition")))
			{
				continue;
			}
			if (!Edit.bApplied || !IsPropertyEditable(Edit.Property, Object))
			{
				const FString Needs = Private::DescribeEditConditionNeeds(*Object, *Edit.Property);
				OutError = Needs.IsEmpty()
					? FString::Printf(
						TEXT("%s cannot be changed because its edit condition (%s) is not met once the values of this call are applied. Give the properties the condition names values that make it pass"),
						*Edit.Property->GetName(), *Edit.Property->GetMetaData(TEXT("EditCondition")))
					: FString::Printf(TEXT("%s cannot be changed because its edit condition (%s) is not met. %s"),
						*Edit.Property->GetName(), *Edit.Property->GetMetaData(TEXT("EditCondition")), *Needs);
				break;
			}
		}
		if (OutError.IsEmpty() && bAppliedEveryChange)
		{
			if (OutChangedProperties)
			{
				OutChangedProperties->Reserve(NumChangedEdits);
				for (const Private::FPropertyEdit& Edit : Edits.Edits)
				{
					if (Edit.Property && !Edit.bUnchanged)
					{
						OutChangedProperties->Add(Edit.Property->GetFName());
					}
				}
			}
			return true;
		}

		if (OutError.IsEmpty())
		{
			OutError = TEXT("the values could not be applied");
		}
		for (int32 AppliedIndex = AppliedEditIndices.Num() - 1; AppliedIndex >= 0; --AppliedIndex)
		{
			const Private::FPropertyEdit& Edit = Edits.Edits[AppliedEditIndices[AppliedIndex]];
			if (Edit.Property && Edit.PreviousValue)
			{
				Private::ApplyPropertyValue(*Object, *Edit.Property, Edit.PreviousValue);
			}
		}
		if (Transaction.IsSet() && !bJoinedTransaction)
		{
			Transaction->Cancel();
		}
		return false;
	}

	bool SaveSettingsConfig(UObject* SettingsObject, FString& OutError)
	{
		if (!SettingsObject)
		{
			OutError = TEXT("there is no settings object to save");
			return false;
		}
		const UClass* Class = SettingsObject->GetClass();
		if (!Class->HasAnyClassFlags(CLASS_Config))
		{
			OutError = FString::Printf(TEXT("%s is not stored in a config file"), *Class->GetName());
			return false;
		}
		if (Class->HasAnyClassFlags(CLASS_DefaultConfig))
		{
			const FString ConfigFilename = SettingsObject->GetDefaultConfigFilename();
			const bool bReadOnly = IFileManager::Get().FileExists(*ConfigFilename) && IFileManager::Get().IsReadOnly(*ConfigFilename);
			if (bReadOnly || !SettingsObject->TryUpdateDefaultConfigFile())
			{
				OutError = FString::Printf(
					TEXT("the values were set for this editor session but could not be saved because the config file %s is not writable. Check it out or make it writable, then set the values again"),
					*ConfigFilename);
				return false;
			}
		}
		else if (Class->HasAnyClassFlags(CLASS_GlobalUserConfig))
		{
			SettingsObject->UpdateGlobalUserConfigFile();
		}
		else if (Class->HasAnyClassFlags(CLASS_ProjectUserConfig))
		{
			SettingsObject->UpdateProjectUserConfigFile();
		}
		else
		{
			SettingsObject->SaveConfig();
		}
		return true;
	}

	bool ResolveAnimSequenceExportPath(const FString& AssetPath, bool bMustBeSavable, FString& OutObjectPath, FString& OutError, bool* bOutReplacesAsset)
	{
		if (bOutReplacesAsset)
		{
			*bOutReplacesAsset = false;
		}
		FString PackageName = AssetPath.TrimStartAndEnd();
		FString AssetName;
		int32 DotIndex = INDEX_NONE;
		if (PackageName.FindChar(TEXT('.'), DotIndex))
		{
			AssetName = PackageName.Mid(DotIndex + 1);
			PackageName.LeftInline(DotIndex);
		}

		FText Reason;
		const bool bIsTooLong = PackageName.Len() >= NAME_SIZE;
		const bool bHasDoubleSlash = PackageName.Contains(TEXT("//"));
		if (bIsTooLong || bHasDoubleSlash
			|| !FPackageName::IsValidLongPackageName(PackageName, /*bIncludeReadOnlyRoots*/ true, &Reason)
			|| PackageName.StartsWith(TEXT("/Script/")) || PackageName.StartsWith(TEXT("/Memory/")))
		{
			const FString ReasonText = bIsTooLong ? FString(TEXT("It is too long.")) : bHasDoubleSlash ? FString(TEXT("It holds a double slash.")) : Reason.ToString();
			OutError = FString::Printf(TEXT("%s is not a valid asset path. %s%sUse a package path such as /Game/Animations/Walk"),
				*AssetPath.Left(Private::MaxNumQuotedCharacters), *ReasonText, ReasonText.IsEmpty() ? TEXT("") : TEXT(" "));
			return false;
		}
		if (bMustBeSavable && !FPackageName::IsValidLongPackageName(PackageName, /*bIncludeReadOnlyRoots*/ false))
		{
			OutError = FString::Printf(TEXT("%s is not in a content folder that can be saved, use a path such as /Game/Animations/Walk"), *AssetPath);
			return false;
		}

		const FString ShortName = FPackageName::GetShortName(FStringView(PackageName));
		if (!AssetName.IsEmpty() && AssetName != ShortName)
		{
			OutError = FString::Printf(TEXT("%s names an asset that differs from its package, use %s"), *AssetPath, *PackageName);
			return false;
		}
		OutObjectPath = PackageName + TEXT(".") + ShortName;

		// An export replaces what lives at the path, which is only safe for another Anim Sequence.
		const FAssetData ExistingAsset = IAssetRegistry::GetChecked().GetAssetByObjectPath(FSoftObjectPath(OutObjectPath));
		const UObject* ExistingObject = StaticFindObject(UObject::StaticClass(), nullptr, *OutObjectPath);
		const bool bOtherAssetClass = ExistingAsset.IsValid() && ExistingAsset.AssetClassPath != UAnimSequence::StaticClass()->GetClassPathName();
		if (bOtherAssetClass || (ExistingObject && !ExistingObject->IsA<UAnimSequence>()))
		{
			OutError = FString::Printf(TEXT("%s already holds an asset that is not an Anim Sequence, choose another path"), *OutObjectPath);
			return false;
		}
		if (bOutReplacesAsset)
		{
			*bOutReplacesAsset = ExistingAsset.IsValid() || ExistingObject != nullptr;
		}

		// A file that cannot be written is found here, before an export replaces the asset in memory.
		FString Filename;
		if (bMustBeSavable && FPackageName::TryConvertLongPackageNameToFilename(PackageName, Filename, FPackageName::GetAssetPackageExtension())
			&& IFileManager::Get().FileExists(*Filename) && IFileManager::Get().IsReadOnly(*Filename))
		{
			OutError = FString::Printf(TEXT("%s cannot be saved because %s is read only. Check the file out, export without saving, or export to another path"),
				*OutObjectPath, *Filename);
			return false;
		}
		return true;
	}

	bool IsSettingsConfigWritable(const UObject* SettingsObject, FString& OutError)
	{
		if (!SettingsObject || !SettingsObject->GetClass()->HasAnyClassFlags(CLASS_DefaultConfig))
		{
			return true;
		}
		const FString ConfigFilename = SettingsObject->GetDefaultConfigFilename();
		if (IFileManager::Get().FileExists(*ConfigFilename) && IFileManager::Get().IsReadOnly(*ConfigFilename))
		{
			OutError = FString::Printf(
				TEXT("the settings of %s are stored in %s, which is read only, so nothing was changed. Check the file out or make it writable, then set the values again"),
				*SettingsObject->GetClass()->GetName(), *ConfigFilename);
			return false;
		}
		return true;
	}

	FScopedAutoGenerateSuppression::FScopedAutoGenerateSuppression()
	{
		if (FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager())
		{
			Manager->PushAutoGenerateSuppression();
			bPushed = true;
		}
	}

	FScopedAutoGenerateSuppression::~FScopedAutoGenerateSuppression()
	{
		FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		if (bPushed && Manager)
		{
			Manager->PopAutoGenerateSuppression();
		}
	}
}
