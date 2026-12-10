// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "JsonSchema/JsonSchemaMetadata.h"

#include "JsonObjectConverter.h"
#include "JsonSchema/JsonSchemaGenerator.h"
#include "JsonVersePath.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "Misc/StringOutputDevice.h"
#include "UObject/Class.h"
#include "UObject/EnumProperty.h"
#include "UObject/PropertyOptional.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StrProperty.h"
#include "UObject/StructOnScope.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"
#include "UObject/Utf8StrProperty.h"
#include "UObject/VerseStringProperty.h"

namespace UE::JsonSchema::Metadata
{
	const FString ParameterDefaultStringErrorPhraseString =
		TEXT("Unable to convert default string to default value for metadata");

	// The UEnum backing an enum property (FEnumProperty or an enum-typed FByteProperty), else null.
	const UEnum* GetSchemaPropertyEnum(const FProperty* Property)
	{
		if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
		{
			return EnumProperty->GetEnum();
		}
		if (const FByteProperty* ByteProperty = CastField<FByteProperty>(Property))
		{
			return ByteProperty->Enum;
		}
		return nullptr;
	}

	// Lists "Identifier = \"DisplayName\"" for enumerators with a meaningfully different DisplayName.
	FString BuildEnumDisplayNameList(const UEnum* Enum)
	{
		FString Result;
		for (int32 Index : FJsonSchemaGenerator::GetSchemaVisibleEnumIndices(Enum))
		{
			const FString Id = Enum->GetAuthoredNameStringByIndex(Index);
#if WITH_EDITOR
			const FString Display = Enum->GetDisplayNameTextByIndex(Index).ToString();
#elif WITH_METADATA
			const FString Display = Enum->HasMetaData(TEXT("DisplayName"), Index) ? Enum->GetMetaData(TEXT("DisplayName"), Index) : FName::NameToDisplayString(Id, false);
#else
			const FString Display = Id;
#endif
			if (Display == Id || Display == FName::NameToDisplayString(Id, false))
			{
				continue;
			}
			Result += FString::Printf(TEXT("%s%s = \"%s\""), Result.IsEmpty() ? TEXT("") : TEXT(", "), *Id, *Display);
		}
		return Result;
	}

	FString GetFunctionDescription(const UFunction* Function)
	{
#if WITH_EDITORONLY_DATA
		FString Tooltip = Function->GetToolTipText().ToString();
		if (!Tooltip.IsEmpty())
		{
			static const FString DoxygenParam(TEXT("@param"));
			static const FString DoxygenReturn(TEXT("@return"));
			static const FString DoxygenSee(TEXT("@see"));
			static const FString TooltipSee(TEXT("See:"));
			static const FString DoxygenNote(TEXT("@note"));
			static const FString TooltipNote(TEXT("Note:"));

			Tooltip.Split(DoxygenParam, &Tooltip, nullptr, ESearchCase::IgnoreCase, ESearchDir::FromStart);
			Tooltip.Split(DoxygenReturn, &Tooltip, nullptr, ESearchCase::IgnoreCase, ESearchDir::FromStart);

			Tooltip.ReplaceInline(*DoxygenSee, *TooltipSee);
			Tooltip.ReplaceInline(*DoxygenNote, *TooltipNote);

			Tooltip.TrimStartAndEndInline();
		}
		return Tooltip;
#else
		return FString();
#endif
	}

	FString GetFunctionParameterDescription(const UFunction* Function, const FProperty* Property)
	{
#if WITH_EDITORONLY_DATA
		const bool bReturnValue = Property->HasAnyPropertyFlags(CPF_ReturnParm);
		const FString TagString = bReturnValue ? TEXT("@return") : TEXT("@param");
		const FString FunctionToolTipText = Function->GetToolTipText().ToString();

		int32 CurrentStringPosition = INDEX_NONE;
		const int32 FullToolTipLength = FunctionToolTipText.Len();
		do
		{
			CurrentStringPosition = FunctionToolTipText.Find(TagString, ESearchCase::IgnoreCase, ESearchDir::FromStart, CurrentStringPosition);
			if (CurrentStringPosition == INDEX_NONE)
			{
				break;
			}

			CurrentStringPosition += TagString.Len();

			if (bReturnValue && CurrentStringPosition < FullToolTipLength && FunctionToolTipText[CurrentStringPosition] == TEXT('s'))
			{
				++CurrentStringPosition;
			}

			while (CurrentStringPosition < FullToolTipLength && FChar::IsWhitespace(FunctionToolTipText[CurrentStringPosition]))
			{
				++CurrentStringPosition;
			}

			if (!bReturnValue)
			{
				FString TagParameterName;
				while (CurrentStringPosition < FullToolTipLength && !FChar::IsWhitespace(FunctionToolTipText[CurrentStringPosition]))
				{
					TagParameterName.AppendChar(FunctionToolTipText[CurrentStringPosition++]);
				}

				if (TagParameterName != Property->GetAuthoredName())
				{
					continue;
				}
			}

			while (CurrentStringPosition < FullToolTipLength && (FChar::IsWhitespace(FunctionToolTipText[CurrentStringPosition]) || FunctionToolTipText[CurrentStringPosition] == TEXT('-')))
			{
				++CurrentStringPosition;
			}

			FString ParameterDescription;
			while (CurrentStringPosition < FullToolTipLength && FunctionToolTipText[CurrentStringPosition] != TEXT('@'))
			{
				while (CurrentStringPosition < FullToolTipLength && FChar::IsLinebreak(FunctionToolTipText[CurrentStringPosition]))
				{
					++CurrentStringPosition;

					while (CurrentStringPosition < FullToolTipLength && FChar::IsWhitespace(FunctionToolTipText[CurrentStringPosition]))
					{
						++CurrentStringPosition;
					}

					if (CurrentStringPosition < FullToolTipLength && !FChar::IsLinebreak(FunctionToolTipText[CurrentStringPosition]))
					{
						ParameterDescription.AppendChar(TEXT(' '));
					}
				}

				if (CurrentStringPosition < FullToolTipLength && FunctionToolTipText[CurrentStringPosition] != TEXT('@'))
				{
					ParameterDescription.AppendChar(FunctionToolTipText[CurrentStringPosition++]);
				}
			}

			ParameterDescription.TrimEndInline();
			if (!ParameterDescription.IsEmpty())
			{
				return ParameterDescription;
			}
		} while (CurrentStringPosition < FullToolTipLength);
#endif
		return FString();
	}

	FString GetPropertyDescription(const FProperty* Property)
	{
#if WITH_EDITORONLY_DATA
		if (const FText PropertyToolTip = Property->GetToolTipText();
			!PropertyToolTip.IsEmpty())
		{
			return PropertyToolTip.ToString();
		}
		if (const UFunction* PropertyOwnerFunction = Cast<UFunction>(Property->GetOwnerStruct()))
		{
			return GetFunctionParameterDescription(PropertyOwnerFunction, Property);
		}
#endif
		return FString();
	}

	FString GetStructDescription(const UStruct* Struct)
	{
#if WITH_EDITORONLY_DATA
		if (const UFunction* Function = Cast<UFunction>(Struct))
		{
			return GetFunctionDescription(Function);
		}
		return Struct->GetToolTipText().ToString();
#else
		return FString();
#endif
	}

	static bool FindFunctionParameterDefaultValue(const UFunction* Function, const FProperty* Property, FString& OutString)
	{
#if WITH_METADATA
		// A default under the param's own name shares that key with the function's own meta-data: the
		// doc comment UHT writes under Comment, or a key naming the param, as WorldContext does.
		const FName PropertyName = Property->GetFName();
		const bool bReservedFunctionMetadataKey =
			PropertyName == TEXT("Comment") ||
			PropertyName == TEXT("ModuleRelativePath") ||
			PropertyName == TEXT("WorldContext") ||
			PropertyName == TEXT("LatentInfo") ||
			PropertyName == TEXT("Tooltip") ||
			PropertyName == TEXT("Category") ||
			PropertyName == TEXT("Keywords") ||
			PropertyName == TEXT("DisplayName") ||
			PropertyName == TEXT("ReturnDisplayName") ||
			PropertyName == TEXT("CompactNodeTitle") ||
			PropertyName == TEXT("DeprecationMessage");
		if (!bReservedFunctionMetadataKey)
		{
			const FString& MetadataDefaultValue = Function->GetMetaData(PropertyName);
			if (!MetadataDefaultValue.IsEmpty())
			{
				OutString = MetadataDefaultValue;
				if (Property->IsA<FClassProperty>() && !FPackageName::IsValidObjectPath(OutString))
				{
					UE_LOGF(LogJson, Warning, "Short class name \"%ls\" in meta data \"%ls\" for function %ls", *OutString, *Property->GetName(), *Function->GetPathName());
					if (UClass* DefaultClass = FindFirstObject<UClass>(*OutString, EFindFirstObjectOptions::None, ELogVerbosity::Warning, TEXT("UE::JsonSchema::Metadata::FindFunctionParameterDefaultValue")))
					{
						OutString = DefaultClass->GetPathName();
					}
				}
				return true;
			}
		}
		if (const FString* DefaultValue = Function->FindMetaData(*(FString(TEXT("CPP_Default_")) + Property->GetName())))
		{
			OutString = *DefaultValue;
			return true;
		}
		if (!bReservedFunctionMetadataKey && Function->HasMetaData(PropertyName))
		{
			OutString.Reset();
			return true;
		}
#endif
		return false;
	}

	template <typename T>
	void GetSoftPathStringsFromStructMemory(const uint8* const StructMemory,
		FString& AssetPathDebugString,
		FString& PackageNameString,
		FString& AssetNameString,
		FString& SubPathString,
		bool& bIsNullSoftPath)
	{
		static_assert(std::is_same_v<T, FSoftObjectPath> || std::is_same_v<T, FSoftClassPath>,
			"GetSoftPathStringsFromStructMemory() - T must be FSoftObjectPath or FSoftClassPath.");

		const FSoftObjectPath* SoftObjectPath = reinterpret_cast<const T*>(StructMemory);
		AssetPathDebugString = SoftObjectPath->GetAssetPathString();
		PackageNameString = SoftObjectPath->GetLongPackageName();
		AssetNameString = SoftObjectPath->GetAssetName();
		SubPathString = SoftObjectPath->GetSubPathString();
		bIsNullSoftPath = SoftObjectPath->IsNull();
	}

	bool SetFunctionStructPropertyDefaultAsNamedNumbersInPropertyMetadata(
		const FString& FunctionDebugName, const FString& FunctionParamPropertyDebugName,
		const FString& ParameterDefaultString,
		const TArray<FString>& NumberValueNames,
		const TSharedRef<FJsonObject>& OutPropertyMetadata)
	{
		static const FString Delimiter = TEXT(",");

		TArray<FString> Parts;
		ParameterDefaultString.ParseIntoArray(Parts, *Delimiter);

		if (Parts.Num() != NumberValueNames.Num())
		{
			UE_LOGF(LogJson, Error, "Function \"%ls\", param property \"%ls\". "
				"%ls.\n"
				"Reason: Default string contains %d values, but %d values were expected.",
				*FunctionDebugName, *FunctionParamPropertyDebugName,
				*ParameterDefaultStringErrorPhraseString,
				Parts.Num(), NumberValueNames.Num());

			return false;
		}

		const TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
		for (int32 I = 0; I < Parts.Num(); I++)
		{
			const FString NumericString = Parts[I].TrimStartAndEnd();

			if (double Value = 0.0;
				LexTryParseString(Value, *NumericString))
			{
				JsonObject->SetNumberField(*NumberValueNames[I], Value);
			}
			else
			{
				UE_LOGF(LogJson, Error, "Function \"%ls\", param property \"%ls\". "
					"%ls.\n"
					"Reason: Parameter default string contains non-double numeric string \"%ls\".\n"
					"Default string: \"%ls\"",
					*FunctionDebugName, *FunctionParamPropertyDebugName,
					*ParameterDefaultStringErrorPhraseString,
					*NumericString,
					*ParameterDefaultString);

				return false;
			}
		}
		OutPropertyMetadata->SetObjectField(TEXT("default"), JsonObject);

		return true;
	}

	bool SetFunctionStructPropertyDefaultInPropertyMetadata(
		const FString& FunctionDebugName,
		const FStructProperty* StructProperty, const FString& ParameterDefaultString,
		const TSharedRef<FJsonObject>& OutPropertyMetadata)
	{
		// This is an struct property. This needs to become a JSON object.
		if (const UScriptStruct* ScriptStruct = StructProperty->Struct)
		{
			// An unlinked struct has no valid size or layout to construct an instance from.
			if (ScriptStruct->GetStructureSize() <= 0)
			{
				return false;
			}
			const_cast<UScriptStruct*>(ScriptStruct)->PrepareCppStructOps();

			const int32 StructMemorySize = ScriptStruct->GetStructureSize();
			uint8* StructMemory = static_cast<uint8*>(FMemory_Alloca_Aligned(StructMemorySize,
				ScriptStruct->GetMinAlignment()));
			FMemory::Memzero(StructMemory, StructMemorySize);

			ScriptStruct->InitializeStruct(StructMemory);

			ON_SCOPE_EXIT
			{
				ScriptStruct->DestroyStruct(StructMemory);
			};

			// A failed import is handled below, so its messages are only reported when the import succeeds
			FStringOutputDevice ImportMessages;
			if (StructProperty->ImportText_Direct(*ParameterDefaultString, StructMemory,
				nullptr, PPF_None, &ImportMessages))
			{
				// Member import failures and non-fatal warnings both arrive as warnings, so the default is kept and the messages logged
				if (!ImportMessages.IsEmpty())
				{
					UE_LOGF(LogJson, Warning, "Function \"%ls\", param property \"%ls\". "
						"Struct property default string imported with messages: %ls\n"
						"Default string: \"%ls\"",
						*FunctionDebugName,
						*StructProperty->GetName(),
						*ImportMessages,
						*ParameterDefaultString);
				}

				// 'Import text' process succeeded, and we can convert the struct to Json directly.
				// But we also need special handling for some particular struct types.

				if (ScriptStruct == TBaseStructure<FSoftObjectPath>::Get() ||
					ScriptStruct == TBaseStructure<FSoftClassPath>::Get())
				{
					// Special handling of FSoftObjectPath/FSoftClassPath, to prevent getting the
					// specialized default, which is a single combined string.
					// NOTE - We initialize from raw memory, so we can't safely use type
					// punning between FSoftObjectPath and derived FSoftClassPath, due to
					// potential differences in memory layout.

					FString AssetPathDebugString, PackageNameString, AssetNameString, SubPathString;
					bool bIsNullSoftPath = false;
					if (ScriptStruct == TBaseStructure<FSoftObjectPath>::Get())
					{
						GetSoftPathStringsFromStructMemory<FSoftObjectPath>(StructMemory,
							AssetPathDebugString, PackageNameString, AssetNameString, SubPathString,
							bIsNullSoftPath);
					}
					else
					{
						GetSoftPathStringsFromStructMemory<FSoftClassPath>(StructMemory,
							AssetPathDebugString, PackageNameString, AssetNameString, SubPathString,
							bIsNullSoftPath);
					}

					if (bIsNullSoftPath || (!PackageNameString.IsEmpty() && !AssetNameString.IsEmpty()))
					{
						const TSharedPtr<FJsonObject> PackageAssetJsonObject = MakeShared<FJsonObject>();
						PackageAssetJsonObject->SetStringField(TEXT("packageName"), PackageNameString);
						PackageAssetJsonObject->SetStringField(TEXT("assetName"), AssetNameString);

						const TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
						JsonObject->SetObjectField(TEXT("assetPath"), PackageAssetJsonObject);
						JsonObject->SetStringField(TEXT("subPathString"), SubPathString);
						OutPropertyMetadata->SetObjectField(TEXT("default"), JsonObject);

						return true;
					}
					else
					{
						UE_LOGF(LogJson, Error, "Function \"%ls\", param property \"%ls\". "
							"%ls.\n"
							"Reason: Property is non-empty soft object or class path struct property, "
							"but asset path \"%ls\" is missing package name \"%ls\" or asset name \"%ls\".\n",
							*FunctionDebugName,
							*StructProperty->GetName(),
							*ParameterDefaultStringErrorPhraseString,
							*AssetPathDebugString,
							*PackageNameString,
							*AssetNameString);

						return false;
					}
				}
				else
				{
					// All other struct types can use standard Struct->JsonObject conversion.

					if (const TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
						FJsonObjectConverter::UStructToJsonObject(
							ScriptStruct, StructMemory, JsonObject.ToSharedRef()))
					{
						OutPropertyMetadata->SetObjectField(TEXT("default"), JsonObject);

						return true;
					}
					else
					{
						UE_LOGF(LogJson, Error, "Function \"%ls\", param property \"%ls\". "
							"%ls.\n"
							"Reason: Property is a struct property, "
							"but property's ScriptStruct type \"%ls\" could not be converted to a JSON object.\n",
							*FunctionDebugName,
							*StructProperty->GetName(),
							*ParameterDefaultStringErrorPhraseString,
							*ScriptStruct->GetPathName());
						return false;
					}
				}
			}
			else
			{
				// ImportText_Direct() failed, usually because the parameter default string is a simple
				// list of numbers, which some properties like FVector will yield. For example,
				// FVector's default string will be something like "1.00,2.00,3.00", which
				// ImportText_Direct() can't handle (see above.) We still want these sorts of defaults
				// to become JSON objects with named values, so we have to handle these parameter default
				// string manually.
				// NOTE - FTransform does not need to be handled here, it works with ImportText_Direct() above.

				TArray<FString> NumberValueNames;

				if (ScriptStruct == TBaseStructure<FVector>::Get() ||
					ScriptStruct == TBaseStructure<FIntVector>::Get())
				{
					NumberValueNames = {"x", "y", "z"};
				}
				else if (ScriptStruct == TBaseStructure<FVector2D>::Get() ||
					ScriptStruct == TBaseStructure<FIntPoint>::Get())
				{
					NumberValueNames = {"x", "y"};
				}
				else if (ScriptStruct == TBaseStructure<FVector4>::Get() ||
					ScriptStruct == TBaseStructure<FQuat>::Get())
				{
					NumberValueNames = {"x", "y", "z", "w"};
				}
				else if (ScriptStruct == TBaseStructure<FRotator>::Get())
				{
					NumberValueNames = {"pitch", "yaw", "roll"};
				}
				else if (ScriptStruct == TBaseStructure<FLinearColor>::Get() ||
					ScriptStruct == TBaseStructure<FColor>::Get())
				{
					NumberValueNames = {"r", "g", "b", "a"};
				}
				else
				{
					UE_LOGF(LogJson, Error, "Function \"%ls\", param property \"%ls\". "
						"%ls.\n"
						"Reason: Property is a struct property, "
						"but property's ScriptStruct type \"%ls\" is currently unsupported.",
						*FunctionDebugName,
						*StructProperty->GetName(),
						*ParameterDefaultStringErrorPhraseString,
						*ScriptStruct->GetPathName());

					return false;
				}

				return SetFunctionStructPropertyDefaultAsNamedNumbersInPropertyMetadata(
					FunctionDebugName, StructProperty->GetName(),
					ParameterDefaultString, NumberValueNames, OutPropertyMetadata);
			}
		}
		else
		{
			UE_LOGF(LogJson, Error, "Function \"%ls\", param property \"%ls\". "
				"%ls.\n"
				"Reason: Property is struct property, but has no underlying ScriptStruct. "
				"It may be part of an unloaded module, or reflection data may be incomplete.",
				*FunctionDebugName,
				*StructProperty->GetName(),
				*ParameterDefaultStringErrorPhraseString);

			return false;
		}
	}

	bool IsStringLikeProperty(TNotNull<const FProperty*> Property)
	{
		if (Property->IsA<FStrProperty>() || Property->IsA<FNameProperty>() || Property->IsA<FTextProperty>()
			|| Property->IsA<FUtf8StrProperty>() || Property->IsA<FVerseStringProperty>())
		{
			return true;
		}
		const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
		return StructProperty && UE::Json::Private::IsVersePathStruct(StructProperty->Struct);
	}

	void SetFunctionPropertyDefaultInPropertyMetadata(
		const UFunction* PropertyOwnerFunction, const FProperty* Property,
		const FJsonSchemaPropertyFilter& PropertyFilter, const TSharedRef<FJsonObject>& OutPropertyMetadata)
	{
		if (Property->HasAnyPropertyFlags(CPF_ReturnParm))
		{
			// Return values don't have defaults.
			return;
		}

		const FString FunctionDebugName = PropertyOwnerFunction->GetName();

		FString ParameterDefaultString;
		const bool bHasDefaultValue = FindFunctionParameterDefaultValue(PropertyOwnerFunction, Property, ParameterDefaultString);

		// A string-like parameter with a declared empty default must remain optional and emit "default": "".
		const bool bHasEmptyStringDefault = IsStringLikeProperty(Property) && bHasDefaultValue && ParameterDefaultString.IsEmpty();

		if (!ParameterDefaultString.IsEmpty())
		{
			if (PropertyFilter.CustomCb && PropertyFilter.CustomCb->IsBound())
			{
				if (PropertyFilter.CustomCb->Execute(Property, ParameterDefaultString, OutPropertyMetadata))
				{
					return;
				}
			}

			if (const UEnum* Enum = GetSchemaPropertyEnum(Property))
			{
				// The default names its entry by value or by name; either way, emit the authored name the
				// schema's enum values use.
				int64 Value = 0;
				const int32 Index = LexTryParseString(Value, *ParameterDefaultString)
					? Enum->GetIndexByValue(Value)
					: Enum->GetIndexByNameString(ParameterDefaultString, EGetByNameFlags::CheckAuthoredName);
				if (Index != INDEX_NONE)
				{
					OutPropertyMetadata->SetStringField(TEXT("default"), Enum->GetAuthoredNameStringByIndex(Index));
				}
				else
				{
					UE_LOGF(LogJson, Error, "Function \"%ls\", param property \"%ls\". "
						"%ls.\n"
						"Reason: The default string is not an entry of enum \"%ls\".\n"
						"Default string: \"%ls\"",
						*FunctionDebugName,
						*Property->GetName(),
						*ParameterDefaultStringErrorPhraseString,
						*Enum->GetName(),
						*ParameterDefaultString);
				}
			}
			else if (Property->IsA<FEnumProperty>())
			{
				UE_LOGF(LogJson, Error, "Function \"%ls\", param property \"%ls\". "
					"%ls.\n"
					"Reason: Property is enum property, but has no underlying enum field. "
					"It may be part of an unloaded module, or reflection data may be incomplete.",
					*FunctionDebugName,
					*Property->GetName(),
					*ParameterDefaultStringErrorPhraseString);
			}
			else if (Property->IsA<FNumericProperty>())
			{
				// This is a normal numeric property. Convert default string to double (ints will end up being rounded in the JSON.)
				OutPropertyMetadata->SetNumberField(TEXT("default"), FCString::Atod(*ParameterDefaultString));
			}
			else if (Property->IsA<FBoolProperty>())
			{
				// Default string will be either 'true' or 'false' only, and needs to become a bool.
				OutPropertyMetadata->SetBoolField(TEXT("default"), (ParameterDefaultString.Compare(TEXT("true"), ESearchCase::IgnoreCase) == 0));
			}
			else if (IsStringLikeProperty(Property))
			{
				// Default is one of the string properties, or a Verse path, and we can use the default as-is.
				OutPropertyMetadata->SetStringField(TEXT("default"), ParameterDefaultString);
			}
			else if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
			{
				// This is an struct property. This needs to become a JSON object, which
				// requires some special handling.
				if (!SetFunctionStructPropertyDefaultInPropertyMetadata(FunctionDebugName, StructProperty, ParameterDefaultString, OutPropertyMetadata))
				{
					UE_LOGF(LogJson, Error, "Function \"%ls\", param property \"%ls\". "
						"%ls.\n"
						"Default string: \"%ls\"",
						*FunctionDebugName,
						*Property->GetName(),
						*ParameterDefaultStringErrorPhraseString,
						*ParameterDefaultString);
				}
			}
			else if (Property->IsA<FObjectProperty>())
			{
				if (ParameterDefaultString == "None")
				{
					OutPropertyMetadata->SetField(TEXT("default"), MakeShared<FJsonValueNull>());
				}
				else
				{
					OutPropertyMetadata->SetStringField(TEXT("default"), ParameterDefaultString);
				}
			}
			else if (const FOptionalProperty* OptionalProperty = CastField<FOptionalProperty>(Property))
			{
				// First see if there is a default based on the property the optional contains.
				SetFunctionPropertyDefaultInPropertyMetadata(PropertyOwnerFunction, OptionalProperty->GetValueProperty(), PropertyFilter, OutPropertyMetadata);
				// If that fails, make sure there is a default and that it's empty/none.
				if (!(OutPropertyMetadata->HasField(TEXT("default"))))
				{
					OutPropertyMetadata->SetField(TEXT("default"), MakeShared<FJsonValueNull>());
				}
			}
			else
			{
				UE_LOGF(LogJson, Error, "Function \"%ls\", param property \"%ls\". "
					"%ls.\n"
					"Reason: Property type \"%ls\" is not recognized.\n"
					"Default string: \"%ls\"",
					*FunctionDebugName,
					*Property->GetName(),
					*ParameterDefaultStringErrorPhraseString,
					*Property->GetClass()->GetName(),
					*ParameterDefaultString);
			}
		}
		else if (bHasEmptyStringDefault)
		{
			// String-like parameter whose declared default is the empty string.
			OutPropertyMetadata->SetStringField(TEXT("default"), FString());
		}
		else if (CastField<FOptionalProperty>(Property))
		{
			// TOptional<T> with no explicit default string: natural state is unset (null).
			OutPropertyMetadata->SetField(TEXT("default"), MakeShared<FJsonValueNull>());
		}
	}

	TSharedPtr<FStructOnScope> MakeDefaultStructInstance(const UScriptStruct* Struct)
	{
		// An unlinked struct has no valid size or layout to construct an instance from.
		if (Struct->GetStructureSize() <= 0)
		{
			return nullptr;
		}
		const_cast<UScriptStruct*>(Struct)->PrepareCppStructOps();
		const TSharedRef<FStructOnScope> DefaultInstance = MakeShared<FStructOnScope>(Struct);
		return DefaultInstance->IsValid() ? DefaultInstance.ToSharedPtr() : nullptr;
	}

	bool HasOverriddenNestedStructDefaults(const FProperty* Member, const void* OwnerDefaultMemory)
	{
		// Only a direct member of a struct has a value in that struct's default instance.
		const UScriptStruct* Owner = Member->GetOwnerVariant().IsUObject() ? Cast<UScriptStruct>(Member->GetOwnerStruct()) : nullptr;
		if (!Owner)
		{
			return false;
		}

		const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Member);
		const FOptionalProperty* OptionalProperty = CastField<FOptionalProperty>(Member);
		const FStructProperty* NestedStructProperty = CastField<FStructProperty>(
			ArrayProperty ? ArrayProperty->Inner : (OptionalProperty ? OptionalProperty->GetValueProperty() : Member));
		if (!NestedStructProperty)
		{
			return false;
		}

		TSharedPtr<FStructOnScope> OwnerDefaultInstance;
		if (!OwnerDefaultMemory)
		{
			OwnerDefaultInstance = MakeDefaultStructInstance(Owner);
			if (!OwnerDefaultInstance)
			{
				return false;
			}
			OwnerDefaultMemory = OwnerDefaultInstance->GetStructMemory();
		}
		const TSharedPtr<FStructOnScope> NestedDefaultInstance = MakeDefaultStructInstance(NestedStructProperty->Struct);
		if (!NestedDefaultInstance)
		{
			return false;
		}

		const void* MemberValue = Member->ContainerPtrToValuePtr<void>(OwnerDefaultMemory);
		const auto DiffersFromNestedDefault = [&](const void* NestedValue)
		{
			return !NestedStructProperty->Struct->CompareScriptStruct(NestedValue, NestedDefaultInstance->GetStructMemory(), PPF_None);
		};

		// Importing into an existing array or optional updates its elements in place. Sets and maps are
		// rebuilt from default-constructed elements, so they are never affected.
		if (ArrayProperty)
		{
			FScriptArrayHelper Helper(ArrayProperty, MemberValue);
			for (int32 Index = 0; Index < Helper.Num(); ++Index)
			{
				if (DiffersFromNestedDefault(Helper.GetRawPtr(Index)))
				{
					return true;
				}
			}
			return false;
		}
		if (OptionalProperty)
		{
			for (int32 Index = 0; Index < Member->ArrayDim; ++Index)
			{
				const void* NestedValue = OptionalProperty->GetValuePointerForReadIfSet(static_cast<const uint8*>(MemberValue) + Index * Member->GetElementSize());
				if (NestedValue && DiffersFromNestedDefault(NestedValue))
				{
					return true;
				}
			}
			return false;
		}
		for (int32 Index = 0; Index < Member->ArrayDim; ++Index)
		{
			if (DiffersFromNestedDefault(static_cast<const uint8*>(MemberValue) + Index * Member->GetElementSize()))
			{
				return true;
			}
		}
		return false;
	}

	// Unlike a UFunction parameter, a plain USTRUCT member has no "unset" state a caller must fill
	// in: once the struct exists, every member already holds a well-defined value from the struct's
	// own default constructor. Reflect that real value as the schema default, sourced directly from
	// a default-constructed instance rather than from any UHT-captured metadata string (struct
	// members have no such metadata -- that capture only ever happens for UFunction parameters).
	void SetStructPropertyDefaultInPropertyMetadata(
		const UScriptStruct* OwnerStruct, const FProperty* Property, const FJsonSchemaPropertyFilter& PropertyFilter,
		const TSharedRef<FJsonObject>& OutPropertyMetadata)
	{
		const TSharedPtr<FStructOnScope> DefaultInstance = MakeDefaultStructInstance(OwnerStruct);
		if (!DefaultInstance)
		{
			return;
		}
		const void* ValuePtr = Property->ContainerPtrToValuePtr<void>(DefaultInstance->GetStructMemory());

		// A registered converter may have replaced this property's schema type; let it override the
		// default too.
		if (PropertyFilter.CustomCb && PropertyFilter.CustomCb->IsBound())
		{
			FString DefaultValueString;
			Property->ExportTextItem_Direct(DefaultValueString, ValuePtr, nullptr, nullptr, PPF_None);
			if (PropertyFilter.CustomCb->Execute(Property, DefaultValueString, OutPropertyMetadata))
			{
				return;
			}
		}

		if (TSharedPtr<FJsonValue> DefaultValue = FJsonObjectConverter::UPropertyToJsonValue(const_cast<FProperty*>(Property), ValuePtr))
		{
			// An empty object/soft reference round-trips through ExportTextItem as the literal text
			// "None" -- normalize it to a real JSON null, matching how an empty reference is
			// represented everywhere else in the generated schema (e.g. an unset TOptional reference).
			FString StringValue;
			if (Property->IsA<FObjectPropertyBase>() && DefaultValue->TryGetString(StringValue) && StringValue == TEXT("None"))
			{
				DefaultValue = MakeShared<FJsonValueNull>();
			}
			OutPropertyMetadata->SetField(TEXT("default"), DefaultValue);
		}
	}

	TSharedRef<FJsonObject> GetPropertyMetadata(TNotNull<const FProperty*> Property, const FJsonSchemaPropertyFilter& PropertyFilter, bool bEnclosingDefaultOverridesStruct)
	{
		const TSharedRef<FJsonObject> PropertyMetadata = MakeShared<FJsonObject>();

		FString Description = GetPropertyDescription(Property);

		// For an enum property, advertise DisplayNames that differ meaningfully from the identifier so
		// a consumer can map a user-facing label to the value (analogous to the min/max enrichment
		// below). Combined with any tooltip rather than overwriting it.
		if (const UEnum* Enum = GetSchemaPropertyEnum(Property))
		{
			const FString DisplayNames = BuildEnumDisplayNameList(Enum);
			if (!DisplayNames.IsEmpty())
			{
				if (!Description.IsEmpty())
				{
					Description += TEXT(" ");
				}
				Description += FString::Printf(TEXT("Value display names: %s."), *DisplayNames);
			}
		}

		if (!Description.IsEmpty())
		{
			PropertyMetadata->SetStringField(TEXT("description"), Description);
		}

		// Add minimum/maximum for numeric properties.
#if WITH_METADATA
		if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(Property))
		{
			if (NumericProperty->HasMetaData("ClampMin"))
			{
				PropertyMetadata->SetNumberField(TEXT("minimum"), NumericProperty->GetDoubleMetaData("ClampMin"));
			}
			if (NumericProperty->HasMetaData("ClampMax"))
			{
				PropertyMetadata->SetNumberField(TEXT("maximum"), NumericProperty->GetDoubleMetaData("ClampMax"));
			}
		}

		if (IsStringLikeProperty(Property))
		{
			const int32 MaxLength = Property->GetIntMetaData("MaxLength");
			if (MaxLength > 0)
			{
				PropertyMetadata->SetNumberField(TEXT("maxLength"), MaxLength);
			}
		}
#endif

		// GetOwnerStruct() walks up through any owning FField, so it also resolves for a container's
		// inner/key/value property (FArrayProperty::Inner, FMapProperty/FSetProperty's key/value) --
		// but that property's offset is relative to one container element, not to the owner's memory.
		// Only handle genuine direct members, whose own Owner is the UStruct/UFunction itself.
		if (Property->GetOwnerVariant().IsUObject())
		{
			// If function, add any parameter defaults. Otherwise, if this is a plain USTRUCT member,
			// reflect its real default-constructed value instead.
			if (const UFunction* PropertyOwnerFunction = Cast<UFunction>(Property->GetOwnerStruct()))
			{
				SetFunctionPropertyDefaultInPropertyMetadata(PropertyOwnerFunction, Property, PropertyFilter, PropertyMetadata);
			}
			else if (const UScriptStruct* OwnerStruct = Cast<UScriptStruct>(Property->GetOwnerStruct()); OwnerStruct && !bEnclosingDefaultOverridesStruct)
			{
				SetStructPropertyDefaultInPropertyMetadata(OwnerStruct, Property, PropertyFilter, PropertyMetadata);
			}
		}

		return PropertyMetadata;
	}

	TSharedRef<FJsonObject> GetStructMetadata(TNotNull<const UStruct*> Struct)
	{
		const TSharedRef<FJsonObject> StructMetadata = MakeShared<FJsonObject>();
		const FString Description = GetStructDescription(Struct);
		if (!Description.IsEmpty())
		{
			StructMetadata->SetStringField(TEXT("description"), Description);
		}
		return StructMetadata;
	}
}
