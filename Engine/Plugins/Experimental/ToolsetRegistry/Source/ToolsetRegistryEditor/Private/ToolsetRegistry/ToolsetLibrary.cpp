// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/ToolsetLibrary.h"

#include "AssetRegistry/AssetRegistryHelpers.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetScriptingUtils.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EditorAssetLibrary.h"
#include "IAssetTools.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Templates/ValueOrError.h"
#include "UObject/OverridableManager.h"
#include "UObject/OverrideEventHelper.h"
#include "UObject/PropertyVisitor.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"
#include "Misc/AssertionMacros.h"
#include "PropertyAccessCheck.h"
#include "UObject/PropertyAccessUtil.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UnrealClient.h"

#include "Modules/ModuleManager.h"

#include "Editor.h"
#include "Editor/Transactor.h"
#include "Editor/EditorEngine.h"
#include "ScopedTransaction.h"

#include "JsonObjectConverter.h"

#include "ToolsetRegistry/AssetHelpers.h"
#include "ToolsetRegistry/JsonConversion.h"
#include "ToolsetRegistry/Module.h"
#include "ToolsetRegistry/NamePatternFilter.h"
#include "ToolsetRegistry/ToolsetErrorReporting.h"
#include "ToolsetRegistry/ToolsetJson.h"
#include "ToolsetRegistry/ToolsetLibraryImpl.h"
#include "ToolsetRegistry/ToolsetPropertyListing.h"
#include "ToolsetRegistry/ToolsetPropertyPath.h"
#include "ToolsetRegistry/ToolsetRegistrySettings.h"
#include "ToolsetRegistry/ToolsetRegistrySubsystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ToolsetLibrary)

namespace UE::ToolsetRegistry::Internal
{
	// Raises the shared script error for an entry point handed an object that has been destroyed.
	void RaiseDestroyedError(const TCHAR* ToolName, const UObject* Object)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("%s: '%s' has been destroyed; query for a current one instead of reusing this reference."),
			ToolName, *Object->GetPathName()));
	}

	// Names the ChildActorTemplate so a refused caller has a supported route to take.
	void RaiseChildActorError(const TCHAR* ToolName, const UObject* Object)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("%s: '%s' belongs to a child actor; per-instance edits are disabled by ")
			TEXT("cac.ExperimentalAllowPerInstanceChildActorProperties and would not persist. Set the ")
			TEXT("property on the owning ChildActorComponent's ChildActorTemplate instead."),
			ToolName, *Object->GetPathName()));
	}

	// For ArrayDim > 1 PropertyToJsonData always yields an array of exactly that many entries, read
	// from the address given, so a leaf element is converted from the array's base and indexed out.
	// LeafStaticArrayIndex carries that index; ElementIndices cannot, being keyed by short name.
	TSharedPtr<FJsonValue> ConvertResolvedLeafToJson(const PropertyPath::FResolved& Resolved)
	{
		FProperty* LeafProperty = Resolved.LeafProperty;
		if (Resolved.LeafStaticArrayIndex != INDEX_NONE)
		{
			const void* BaseAddress = static_cast<const uint8*>(Resolved.LeafAddress)
				- Resolved.LeafStaticArrayIndex * LeafProperty->GetElementSize();
			return ToolsetJson::PropertyToJsonData(LeafProperty, BaseAddress)->AsArray()[Resolved.LeafStaticArrayIndex];
		}
		return ToolsetJson::PropertyToJsonData(LeafProperty, Resolved.LeafAddress);
	}

	// The top-level property of a dotted or subscripted path, or null when the path does not parse or its first segment names none.
	FProperty* FindLeadingProperty(const UClass* ObjectClass, const FString& Path)
	{
		const TValueOrError<TArray<PropertyPath::FSegment>, FString> Parsed = PropertyPath::Parse(Path);
		if (Parsed.HasError() || Parsed.GetValue().IsEmpty())
		{
			return nullptr;
		}
		return PropertyListing::FindPropertyByName(ObjectClass, Parsed.GetValue()[0].Name);
	}

	// The shortest prefix of Path whose property records an override of its own, or an empty path when none does. Equal
	// to Path when the override is Path's own, shorter when Path inherits it from a property above.
	FPropertyVisitorPath FindOverridingPrefix(const UObject* Object, const FPropertyVisitorPath& Path)
	{
		FPropertyVisitorPath Prefix;
		for (const FPropertyVisitorInfo& Info : Path.GetPath())
		{
			Prefix.Push(Info);
			bool bInherited = false;
			const EOverriddenPropertyOperation Operation =
				FOverridableManager::Get().GetOverriddenPropertyOperation(Object, Prefix, &bInherited);
			if (Operation == EOverriddenPropertyOperation::Replace && !bInherited)
			{
				return Prefix;
			}
		}
		return FPropertyVisitorPath();
	}

	// Tests "ClassName.TopLevelName" against every configured property block pattern, walking up the class hierarchy.
	bool IsPropertyBlocked(
		const UClass* ObjectClass, const FString& TopLevelName, const TArray<FRegexPattern>& PropertyBlockPatterns)
	{
		for (const UClass* Class = ObjectClass; Class; Class = Class->GetSuperClass())
		{
			const FString Composed = FString::Printf(TEXT("%s.%s"), *Class->GetName(), *TopLevelName);
			for (const FRegexPattern& Pattern : PropertyBlockPatterns)
			{
				FRegexMatcher Matcher(Pattern, Composed);
				if (Matcher.FindNext())
				{
					return true;
				}
			}
		}
		return false;
	}

	// Refuses a property the block list names, with an error fragment to compose as "'<Path>' <error>".
	TValueOrError<void, FString> CheckPropertyNotBlocked(
		const UObject* Object, const FProperty* Property, const TArray<FRegexPattern>& PropertyBlockPatterns)
	{
		// Composed from the property's wire name rather than the caller's spelling: resolution ignores case, while a
		// "/regex/" block entry does not.
		if (!PropertyBlockPatterns.IsEmpty() &&
			IsPropertyBlocked(Object->GetClass(), PropertyListing::ToWireKey(Property), PropertyBlockPatterns))
		{
			return MakeError(FString(TEXT("is blocked by UToolsetRegistrySettings::SetObjectPropertiesBlockedProperties")));
		}
		return MakeValue();
	}

	// Refuses a path whose leading property the caller may not write, or the block list names, with the same error
	// fragment. Gated on the leading property before resolving, so the resolver's diagnosis never discloses a container's
	// range or a map's keys to a caller who may not write the property at all.
	TValueOrError<void, FString> CheckCanSetPath(
		const UObject* Object, const FProperty* LeadingProperty, const TArray<FRegexPattern>& PropertyBlockPatterns)
	{
		TValueOrError<void, FString> AccessCheck = CheckCanSetProperty(Object, LeadingProperty);
		if (AccessCheck.HasError())
		{
			return AccessCheck;
		}
		return CheckPropertyNotBlocked(Object, LeadingProperty, PropertyBlockPatterns);
	}

	// False, with the error raised under ToolName, for an object no property of which may be written: destroyed, part of
	// a child actor while per-instance editing is off, or of a class on SetObjectPropertiesBlockedClasses.
	bool CheckCanEditObject(const TCHAR* ToolName, const UObject* Object)
	{
		if (!IsValid(Object))
		{
			RaiseDestroyedError(ToolName, Object);
			return false;
		}
		if (IsPerInstanceChildActorEditingBlocked(Object))
		{
			RaiseChildActorError(ToolName, Object);
			return false;
		}
		const TArray<FRegexPattern> ClassBlockPatterns =
			CompilePatterns(GetDefault<UToolsetRegistrySettings>()->SetObjectPropertiesBlockedClasses);
		for (const UClass* Class = Object->GetClass(); Class; Class = Class->GetSuperClass())
		{
			const FString ClassName = Class->GetName();
			for (const FRegexPattern& Pattern : ClassBlockPatterns)
			{
				FRegexMatcher Matcher(Pattern, ClassName);
				if (Matcher.FindNext())
				{
					UKismetSystemLibrary::RaiseScriptError(FString::Printf(
						TEXT("%s on '%s' (%s): class '%s' is on the list ")
						TEXT("UToolsetRegistrySettings::SetObjectPropertiesBlockedClasses"),
						ToolName, *Object->GetPathName(), *Object->GetClass()->GetName(), *ClassName));
					return false;
				}
			}
		}
		return true;
	}

	// A property to reset, with the visitor path FOverridableManager records its override under.
	struct FResettableProperty
	{
		PropertyPath::FResolved Resolved;
		FPropertyVisitorPath OverridePath;
	};

	// Resolves Path on Object behind the top-level gates SetObjectProperties applies. On an object that tracks overrides a
	// subscript is refused, as an override covers its container whole. The error is a fragment to compose as "'<Path>' <error>".
	TValueOrError<FResettableProperty, FString> ResolveResettableProperty(
		UObject* Object, const FString& Path, const TArray<FRegexPattern>& PropertyBlockPatterns)
	{
		if (const FProperty* LeadingProperty = FindLeadingProperty(Object->GetClass(), Path))
		{
			TValueOrError<void, FString> Gate = CheckCanSetPath(Object, LeadingProperty, PropertyBlockPatterns);
			if (Gate.HasError())
			{
				return MakeError(Gate.StealError());
			}
		}
		TValueOrError<PropertyPath::FResolved, FString> Resolved = PropertyPath::ResolveOnObject(Object, Path);
		if (Resolved.HasError())
		{
			return MakeError(Resolved.GetError());
		}
		FResettableProperty Result;
		Result.Resolved = Resolved.StealValue();
		if (FOverridableManager::Get().IsEnabled(Object))
		{
			if (!Result.Resolved.ElementIndices.IsEmpty() || Result.Resolved.LeafStaticArrayIndex != INDEX_NONE)
			{
				return MakeError(FString(TEXT(
					"names one element; an override covers its container whole, so name the container without the subscript")));
			}
			for (const FProperty* Property : Result.Resolved.Chain)
			{
				Result.OverridePath.Push(FPropertyVisitorInfo(Property));
			}
		}
		return MakeValue(MoveTemp(Result));
	}

	// One ErrorLines entry per struct or property, with every offending path grouped under it, so
	// an array of structs that all reject the same field reports once rather than once per element.
	void AppendNestedFailureLines(
		TArray<FString>& ErrorLines,
		const TArray<FUnmatchedKey>& NestedUnmatchedKeys,
		const TArray<FConversionFailure>& ConversionFailures)
	{
		TArray<const UStruct*> StructOrder;
		TMap<const UStruct*, TArray<FUnmatchedKey>> KeysByStruct;
		for (const FUnmatchedKey& Unmatched : NestedUnmatchedKeys)
		{
			TArray<FUnmatchedKey>& Group = KeysByStruct.FindOrAdd(Unmatched.Struct);
			if (Group.IsEmpty())
			{
				StructOrder.Add(Unmatched.Struct);
			}
			Group.Add(Unmatched);
		}

		for (const UStruct* Struct : StructOrder)
		{
			const TArray<FUnmatchedKey>& Group = KeysByStruct[Struct];

			TArray<FString> BadPaths;
			for (const FUnmatchedKey& Unmatched : Group)
			{
				BadPaths.Add(Unmatched.Path);
			}

			ErrorLines.Add(DescribeUnmatchedKeysOnStruct(Struct, BadPaths));
		}

		// Leaf writes that failed to deserialize, grouped by the property whose write failed, so an
		// array whose elements all fail the same way reports the expected shape once and lists every
		// offending path. Reports at whatever depth JsonDataToProperty rejected the value.
		TArray<const FProperty*> FailedPropOrder;
		TMap<const FProperty*, TArray<FString>> FailedPathsByProp;
		for (const FConversionFailure& Failure : ConversionFailures)
		{
			TArray<FString>& Group = FailedPathsByProp.FindOrAdd(Failure.Property);
			if (Group.IsEmpty())
			{
				FailedPropOrder.Add(Failure.Property);
			}
			Group.Add(Failure.Path);
		}

		for (const FProperty* FailedProp : FailedPropOrder)
		{
			TArray<FString> BadPaths;
			for (const FString& Path : FailedPathsByProp[FailedProp])
			{
				BadPaths.Add(FString::Printf(TEXT("'%s'"), *Path));
			}
			FString Line = FString::Printf(TEXT("could not set %s"), *FString::Join(BadPaths, TEXT(", ")));
			if (FailedProp)
			{
				if (TSharedPtr<FJsonValue> Exemplar = BuildExemplarJson(FailedProp))
				{
					Line += FString::Printf(TEXT("; expected shape: %s"), *JsonToString(Exemplar.ToSharedRef()));
				}
			}
			ErrorLines.Add(Line);
		}
	}

	// A caller-supplied path may be a Content Browser virtual path or contain "..", neither of
	// which the root/prefix/visibility checks below understand directly.
	bool TryNormalizeVirtualPath(const FString& Path, FString& OutNormalizedPath)
	{
		return AssetScriptingUtils::TryConvertToInternalPath(Path, OutNormalizedPath);
	}
}

namespace ToolsetLibraryPrivate
{
	enum class EKeyAccess : uint8
	{
		Allowed,
		/** Refused by an edit gate, but the value equals the current one, so it is accepted without a write. Reason names the gate. */
		Unchanged,
		Refused,
	};

	/** A SetObjectProperties key's verdict at the access gate. */
	struct FKeyAccess
	{
		EKeyAccess Access = EKeyAccess::Allowed;
		FString Reason;
	};

	/**
	 * Whether the key is refused: by its gate, or accepted unwritten while the caller asks to pin it on an object that
	 * tracks overrides, as a pin needs a record the gate forbids.
	 */
	bool IsKeyRefused(const FKeyAccess& KeyAccess, const UObject* Object, ESetObjectPropertiesFlags Flags)
	{
		return KeyAccess.Access == EKeyAccess::Refused ||
			(KeyAccess.Access == EKeyAccess::Unchanged &&
			 EnumHasAnyFlags(Flags, ESetObjectPropertiesFlags::OverrideUnchangedValues) &&
			 FOverridableManager::Get().IsEnabled(Object));
	}

	/** Compared by length and memory, as FString::Equals and FStringView::Equals stop at an embedded NUL. */
	bool IsSameString(FStringView Lhs, FStringView Rhs)
	{
		return Lhs.Len() == Rhs.Len() && FMemory::Memcmp(Lhs.GetData(), Rhs.GetData(), Lhs.Len() * sizeof(TCHAR)) == 0;
	}

	/** JSON equality that, unlike FJsonValue::CompareEqual, compares strings and object keys case-sensitively, never across types, and NaN equal to NaN. */
	bool IsSameJson(const FJsonValue& Lhs, const FJsonValue& Rhs)
	{
		if (Lhs.Type != Rhs.Type)
		{
			return false;
		}

		switch (Lhs.Type)
		{
		case EJson::None:
		case EJson::Null:
			return true;
		case EJson::String:
			return IsSameString(Lhs.AsString(), Rhs.AsString());
		case EJson::Number:
		{
			const double LhsNumber = Lhs.AsNumber();
			const double RhsNumber = Rhs.AsNumber();
			return LhsNumber == RhsNumber || (FMath::IsNaN(LhsNumber) && FMath::IsNaN(RhsNumber));
		}
		case EJson::Boolean:
			return Lhs.AsBool() == Rhs.AsBool();
		case EJson::Array:
		{
			const TArray<TSharedPtr<FJsonValue>>& LhsArray = Lhs.AsArray();
			const TArray<TSharedPtr<FJsonValue>>& RhsArray = Rhs.AsArray();
			if (LhsArray.Num() != RhsArray.Num())
			{
				return false;
			}
			for (int32 Index = 0; Index < LhsArray.Num(); ++Index)
			{
				if (!LhsArray[Index].IsValid() || !RhsArray[Index].IsValid() || !IsSameJson(*LhsArray[Index], *RhsArray[Index]))
				{
					return false;
				}
			}
			return true;
		}
		case EJson::Object:
		{
			const TSharedPtr<FJsonObject>& LhsObject = Lhs.AsObject();
			const TSharedPtr<FJsonObject>& RhsObject = Rhs.AsObject();
			if (!LhsObject.IsValid() || !RhsObject.IsValid() || LhsObject->Values.Num() != RhsObject->Values.Num())
			{
				return false;
			}
			// Matched by a scan rather than Values.Find, whose key comparison ignores case
			for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : LhsObject->Values)
			{
				const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>* RhsPair = nullptr;
				for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Candidate : RhsObject->Values)
				{
					if (IsSameString(Candidate.Key.ToView(), Pair.Key.ToView()))
					{
						RhsPair = &Candidate;
						break;
					}
				}
				if (!RhsPair || !Pair.Value.IsValid() || !RhsPair->Value.IsValid() || !IsSameJson(*Pair.Value, *RhsPair->Value))
				{
					return false;
				}
			}
			return true;
		}
		}
		return false;
	}

	/** A bracketed or dotted key as the caller wrote it, with its value. */
	struct FPathValue
	{
		FString Path;
		TSharedPtr<FJsonValue> Value;
	};

	/**
	 * Whether JsonValue is what GetObjectProperties gives for Path, or for Property when Path is empty, so writing it would change
	 * nothing. Compared as JSON rather than converted, so nothing is constructed or truncated for a value that may be refused.
	 */
	bool IsUnchanged(UObject* Object, FProperty* Property, const FString& Path, const TSharedPtr<FJsonValue>& JsonValue)
	{
		using namespace UE::ToolsetRegistry::Internal;

		if (!JsonValue.IsValid())
		{
			return false;
		}

		TSharedPtr<FJsonValue> CurrentJson;
		if (!Path.IsEmpty())
		{
			// Resolved only to compare; the diagnosis is dropped, so it discloses nothing about a property the caller may not write
			TValueOrError<PropertyPath::FResolved, FString> Resolved = PropertyPath::ResolveOnObject(Object, Path);
			if (Resolved.HasError())
			{
				return false;
			}
			CurrentJson = ConvertResolvedLeafToJson(Resolved.GetValue());
		}
		else
		{
			CurrentJson = ToolsetJson::PropertyToJsonData(Property, Property->ContainerPtrToValuePtr<void>(Object));
		}
		return CurrentJson.IsValid() && IsSameJson(*JsonValue, *CurrentJson);
	}

	/**
	 * Gates a key on Property, its own or a path key's leading one. Get output passes an edit gate, so it sets back unchanged: the key's
	 * JsonValue is compared whole, or each of PathValues at its own path where the key stands for paths the caller wrote.
	 */
	FKeyAccess CheckKeyAccess(UObject* Object, FProperty* Property, TConstArrayView<FPathValue> PathValues, const TSharedPtr<FJsonValue>& JsonValue)
	{
		using namespace UE::PropertyEditor;

		FKeyAccess KeyAccess;
		const FPropertyAccessResult Result = UE::PropertyEditor::CheckCanSetProperty(Object, Property);
		if (Result.IsAllowed())
		{
			return KeyAccess;
		}

		if (Result.Denial == EPropertyAccessDenial::CannotEditChange || Result.Denial == EPropertyAccessDenial::DisabledByEditCondition)
		{
			// The edit gates are checked ahead of the allow-list, so a property hidden from Get is refused on the allow-list's terms,
			// rather than accepted unchanged, which would disclose whether a guess matches its value
			const FPropertyAccessResult ReadResult = CheckCanGetProperty(Object, Property);
			if (!ReadResult.IsAllowed())
			{
				KeyAccess.Access = EKeyAccess::Refused;
				KeyAccess.Reason = UE::ToolsetRegistry::Internal::DescribeSetDenial(ReadResult);
				return KeyAccess;
			}

			bool bUnchanged = PathValues.IsEmpty() ? IsUnchanged(Object, Property, FString(), JsonValue) : true;
			for (const FPathValue& PathValue : PathValues)
			{
				bUnchanged = bUnchanged && IsUnchanged(Object, Property, PathValue.Path, PathValue.Value);
			}
			if (bUnchanged)
			{
				KeyAccess.Access = EKeyAccess::Unchanged;
				KeyAccess.Reason = UE::ToolsetRegistry::Internal::DescribeSetDenial(Result);
				return KeyAccess;
			}
		}

		KeyAccess.Access = EKeyAccess::Refused;
		KeyAccess.Reason = UE::ToolsetRegistry::Internal::DescribeSetDenial(Result);
		return KeyAccess;
	}
} // namespace ToolsetLibraryPrivate

bool UToolsetLibrary::IsClassAllowed(const UClass* Class)
{
	return UE::PropertyEditor::IsClassAllowed(Class);
}

FString UToolsetLibrary::ListStructProperties(
	const UStruct* Struct, bool bUserVisiblePropertiesOnly, const FString& RootPath, int32 MaxDepth)
{
	using namespace UE::ToolsetRegistry::Internal;

	if (!Struct)
	{
		return FString();
	}
	if (!IsValid(Struct))
	{
		RaiseDestroyedError(TEXT("ListStructProperties"), Struct);
		return FString();
	}
	// For the user-visible view, omit whatever the read gate would refuse, so the schema agrees with the
	// per-property check GetObjectProperties applies below. A full-property request lists every property
	// including ones that cannot be read, which also discloses names a permission list would hide.
	TSet<FString> SkipAuthoredNames;
	if (bUserVisiblePropertiesOnly)
	{
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			if (!UE::ToolsetRegistry::Internal::PropertyListing::IsPropertyListable(
					Struct, *It, bUserVisiblePropertiesOnly))
			{
				SkipAuthoredNames.Add(It->GetAuthoredName());
			}
		}
	}

	FString JsonProperties;
	TSharedPtr<FJsonObject> ClassSchema =
		UE::ToolsetRegistry::Internal::ToolsetJson::StructToJsonSchema(
			Struct, bUserVisiblePropertiesOnly, SkipAuthoredNames);
	if (!ClassSchema)
	{
		return JsonProperties;
	}
	const TSharedPtr<FJsonObject>* ClassProperties = nullptr;
	if (ClassSchema->TryGetObjectField(TEXT("properties"), ClassProperties))
	{
		check(ClassProperties);
		TSharedRef<FJsonObject> ResultProperties = ClassProperties->ToSharedRef();
		if (!RootPath.IsEmpty() || MaxDepth > 0)
		{
			TValueOrError<TSharedPtr<FJsonObject>, FString> Subtree =
				UE::ToolsetRegistry::Internal::PropertyListing::ExtractSchemaSubtree(
					ResultProperties, Struct, RootPath, MaxDepth);
			if (Subtree.HasError())
			{
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(
					TEXT("ListStructProperties on '%s' at '%s': %s"),
					*Struct->GetName(), *RootPath, *Subtree.GetError()));
				return FString();
			}
			ResultProperties = Subtree.GetValue().ToSharedRef();
		}
		JsonProperties = UE::ToolsetRegistry::Internal::JsonToString(ResultProperties);
	}
	return JsonProperties;
}

TArray<FString> UToolsetLibrary::ListObjectPropertyNames(
	const UObject* Object, bool bUserVisiblePropertiesOnly, const FString& RootPath, const FString& NameFilter, int32 MaxDepth)
{
	using namespace UE::ToolsetRegistry::Internal;

	if (!Object)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Null object provided"));
		return {};
	}
	if (!IsValid(Object))
	{
		RaiseDestroyedError(TEXT("ListObjectPropertyNames"), Object);
		return {};
	}

	// A UStruct argument names a type rather than an instance, so the walk gets no memory and
	// containers report unknown occupancy.
	const UStruct* Struct = Cast<UStruct>(Object);
	const void* Container = Struct ? nullptr : static_cast<const void*>(Object);
	if (!Struct)
	{
		Struct = Object->GetClass();
	}

	TValueOrError<TArray<FString>, FString> Listing = PropertyListing::RenderInstanceNames(
		Struct, Container, bUserVisiblePropertiesOnly, RootPath, NameFilter, MaxDepth);
	if (Listing.HasError())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("ListObjectPropertyNames on '%s' (%s): %s"),
			*Object->GetPathName(), *Object->GetClass()->GetName(), *Listing.GetError()));
		return {};
	}
	return Listing.StealValue();
}

FString UToolsetLibrary::GetObjectProperties(const UObject* Object, const TArray<FName>& PropertyNames)
{
	using namespace UE::ToolsetRegistry::Internal;

	if (!Object)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Null object provided"));
		return FString();
	}
	if (!IsValid(Object))
	{
		RaiseDestroyedError(TEXT("GetObjectProperties"), Object);
		return FString();
	}
	TSharedPtr<FJsonObject> PropertyData = MakeShared<FJsonObject>();
	// One entry per unreadable request: the quoted name, then a reason only when resolving a path gave one.
	TArray<FString> UnreadableProperties;
	for (const FName& PropertyName : PropertyNames)
	{
		const FString NameString = PropertyName.ToString();
		if (!NameString.Contains(TEXT(".")) && !PropertyPath::HasSubscript(NameString))
		{
			FProperty* Property = PropertyListing::FindPropertyByName(Object->GetClass(), NameString);
			if (!Property || !UE::PropertyEditor::CheckCanGetProperty(Object, Property).IsAllowed())
			{
				UnreadableProperties.Add(FString::Printf(TEXT("'%s'"), *NameString));
				continue;
			}
			PropertyData->SetField(
				NameString,
				ToolsetJson::PropertyToJsonData(Property, Property->ContainerPtrToValuePtr<void>(Object)));
			continue;
		}

		// Gated before resolving: the resolve error for "HiddenProperty.X" would otherwise disclose
		// HiddenProperty's existence and C++ type. Only the top-level segment is gated, matching the
		// plain-name path above; per-hop gating is deferred.
		const FProperty* LeadingProperty = FindLeadingProperty(Object->GetClass(), NameString);
		if (LeadingProperty && !UE::PropertyEditor::CheckCanGetProperty(Object, LeadingProperty).IsAllowed())
		{
			UnreadableProperties.Add(FString::Printf(TEXT("'%s'"), *NameString));
			continue;
		}

		TValueOrError<PropertyPath::FResolved, FString> Resolved =
			PropertyPath::ResolveOnObject(const_cast<UObject*>(Object), NameString);
		if (Resolved.HasError())
		{
			// A map key miss lists the existing keys verbatim, so a line break in one of them would read as another entry.
			const FString Reason = Resolved.GetError().Replace(TEXT("\n"), TEXT("\\n"));
			UnreadableProperties.Add(FString::Printf(TEXT("'%s': %s"), *NameString, *Reason));
			continue;
		}
		PropertyData->SetField(NameString, ConvertResolvedLeafToJson(Resolved.GetValue()));
	}
	if (!UnreadableProperties.IsEmpty())
	{
		// A raise replaces the returned values, so say when the rest of the request is worth sending again.
		const TCHAR* RetryHint = PropertyData->Values.IsEmpty() ? TEXT("") :
			TEXT("\nThe other requested properties are readable: request them again without the ones listed above.");
		// Individual messages already use "; " internally (e.g. a map-key-miss's key list), so join
		// with something that cannot be confused for a separator inside one message.
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("GetObjectProperties on '%s' (%s): the following properties could not be read:\n  - %s%s"),
			*Object->GetPathName(), *Object->GetClass()->GetName(),
			*FString::Join(UnreadableProperties, TEXT("\n  - ")), RetryHint));
	}
	return JsonToString(PropertyData.ToSharedRef());
}

FString UToolsetLibrary::StructToJson(const FInstancedStruct& Value)
{
	using namespace UE::ToolsetRegistry::Internal;

	const UScriptStruct* Struct = Value.GetScriptStruct();
	if (!Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("StructToJson: the value holds no struct"));
		return FString();
	}
	// Converted as a property of the struct's type, so a converter registered for the type, such as
	// FTransform's, converts it whole, as it would a tool parameter. Heap-allocated because an FField
	// gets its class from its operator new. Owned by the struct, as a member of it would be, because a
	// converter may walk the owner chain of any property it is offered (GetOwnerClass and GetOwnerStruct,
	// for one, cast it with a check), and an ownerless property would take the editor down.
	const TUniquePtr<FStructProperty> Property = MakeUnique<FStructProperty>(
		FFieldVariant(const_cast<UScriptStruct*>(Struct)), NAME_None);
	Property->Struct = const_cast<UScriptStruct*>(Struct);
	Property->SetElementSize(Struct->GetStructureSize());
	const TSharedPtr<FJsonValue> Json = ToolsetJson::PropertyToJsonData(Property.Get(), Value.GetMemory());
	if (!Json.IsValid())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("StructToJson: could not convert a %s"), *Struct->GetName()));
		return FString();
	}
	return JsonToString(Json.ToSharedRef());
}

bool UToolsetLibrary::SetObjectProperties(UObject* Object, const FString& PropertiesJson,
	ESetObjectPropertiesFlags Flags, const FString& PropertyListHint)
{
	TArray<FName> Ignored;
	return SetObjectProperties(Object, PropertiesJson, Ignored, Flags, PropertyListHint);
}

bool UToolsetLibrary::SetObjectProperties(UObject* Object, const FString& PropertiesJson, EBypassContainerCheck BypassContainerCheck,
	const FString& PropertyListHint)
{
	const ESetObjectPropertiesFlags Flags = BypassContainerCheck == EBypassContainerCheck::Yes ?
		ESetObjectPropertiesFlags::BypassContainerCheck : ESetObjectPropertiesFlags::None;
	return SetObjectProperties(Object, PropertiesJson, Flags, PropertyListHint);
}

bool UToolsetLibrary::SetObjectProperties(UObject* Object, const FString& PropertiesJson,
	TArray<FName>& OutSetPropertyNames, ESetObjectPropertiesFlags Flags, const FString& PropertyListHint)
{
	using namespace UE::ToolsetRegistry::Internal;

	if (!Object)
	{
		return false;
	}
	if (!CheckCanEditObject(TEXT("SetObjectProperties"), Object))
	{
		return false;
	}

	TSharedPtr<FJsonObject> PropertyData =
		JsonStringToJsonObject(PropertiesJson);
	if (!PropertyData.IsValid())
	{
		// Any malformed or non-object JSON fails here, including a JSON object sent in place of the
		// JSON-encoded string, which arrives empty.
		static constexpr int32 MaxEchoedChars = 120;
		const FString Received = PropertiesJson.IsEmpty()
			? FString(TEXT("an empty string (a JSON object passed as the string arrives empty)."))
			: FString::Printf(TEXT("'%s%s'."), *PropertiesJson.Left(MaxEchoedChars),
				PropertiesJson.Len() > MaxEchoedChars ? TEXT("...") : TEXT(""));
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetObjectProperties on '%s' (%s): the properties argument is not a JSON object "
				"such as {\"PropertyName\":value}. Received %s"),
			*Object->GetPathName(), *Object->GetClass()->GetName(), *Received));
		return false;
	}

	const UClass* ObjectClass = Object->GetClass();

	// Desugar dotted keys into the nested-JSON shape before anything below inspects PropertyData's
	// keys: the block lists and unmatched-key reporting both key off the JSON object's top-level
	// fields, and a dotted key must be judged exactly as its equivalent nested form would be.
	TArray<ToolsetLibraryPrivate::FPathValue> KeysBeforeDesugar;
	for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : PropertyData->Values)
	{
		KeysBeforeDesugar.Add({ FString(Pair.Key.ToView()), Pair.Value });
	}
	TArray<FString> SubscriptedKeys;
	TMap<FString, FString> DesugaredTopLevelKeys;
	if (TValueOrError<void, FString> Desugar = PropertyPath::DesugarDottedKeys(
			PropertyData.ToSharedRef(), SubscriptedKeys, DesugaredTopLevelKeys);
		Desugar.HasError())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetObjectProperties on '%s' (%s): %s"),
			*Object->GetPathName(), *ObjectClass->GetName(), *Desugar.GetError()));
		return false;
	}

	const TArray<FRegexPattern> PropertyBlockPatterns =
		CompilePatterns(GetDefault<UToolsetRegistrySettings>()->SetObjectPropertiesBlockedProperties);

	// Kept on failure, so writes that landed before a refused key can still be undone.
	const FScopedTransaction Transaction(NSLOCTEXT("ToolsetLibrary", "SetObjectProperties", "Set Object Properties"));

	// Unmatched JSON keys surface with their dotted path where ImportPropertyWithNotify recurses into a struct.
	// A value reaching EmitValueSet instead (object properties, FInstancedStruct, converter implementors)
	// reports them as converter diagnostics, which refuse that value whole.
	TArray<FString> ErrorLines;
	TArray<FString> UnknownTopLevelKeys;

	// Every key is gated on the object as it was before any key is written, so key order never changes the outcome.
	// A value gated off by another key of the same call is refused; the caller sets that key first, in an earlier call.
	TMap<FString, ToolsetLibraryPrivate::FKeyAccess> KeyAccesses;
	for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : PropertyData->Values)
	{
		const FString Key(Pair.Key.ToView());
		const bool bSubscripted = SubscriptedKeys.Contains(Key);
		TArray<ToolsetLibraryPrivate::FPathValue> PathValues;
		if (bSubscripted)
		{
			PathValues.Add({ Key, Pair.Value });
		}
		else if (!KeysBeforeDesugar.ContainsByPredicate([&Key](const ToolsetLibraryPrivate::FPathValue& Before) { return Before.Path == Key; }))
		{
			// Desugared from dotted keys, so the merged object is only part of the property; each is compared at the path it was written to
			for (const ToolsetLibraryPrivate::FPathValue& Before : KeysBeforeDesugar)
			{
				if (Before.Path.StartsWith(Key + TEXT("."), ESearchCase::IgnoreCase) && !PropertyData->HasField(Before.Path))
				{
					PathValues.Add(Before);
				}
			}
		}
		if (FProperty* Property = bSubscripted ? FindLeadingProperty(ObjectClass, Key) : PropertyListing::FindPropertyByName(ObjectClass, Pair.Key.ToView()))
		{
			KeyAccesses.Add(Key, ToolsetLibraryPrivate::CheckKeyAccess(Object, Property, PathValues, Pair.Value));
		}
	}

	for (const TPair<UE::FSharedString, TSharedPtr<FJsonValue>>& Pair : PropertyData->Values)
	{
		const UE::FSharedString& Key = Pair.Key;

		// Bracketed keys don't name a top-level FProperty (FindPropertyByName below would just miss),
		// so they are handled in their own pass after this loop, once every plain key has resolved.
		if (SubscriptedKeys.Contains(FString(Key.ToView())))
		{
			continue;
		}

		FProperty* Property = PropertyListing::FindPropertyByName(ObjectClass, Key.ToView());
		if (!Property)
		{
			// Collect and report together after the loop: every miss is against the same class, so
			// one line lists them all with a single valid-property list.
			UnknownTopLevelKeys.Add(FString(Key.ToView()));
			continue;
		}

		const ToolsetLibraryPrivate::FKeyAccess& KeyAccess = KeyAccesses.FindChecked(FString(Key.ToView()));
		if (ToolsetLibraryPrivate::IsKeyRefused(KeyAccess, Object, Flags))
		{
			ErrorLines.Add(FString::Printf(TEXT("'%s' %s"), *FString(Key.ToView()), *KeyAccess.Reason));
			continue;
		}
		if (const TValueOrError<void, FString> Blocked = CheckPropertyNotBlocked(Object, Property, PropertyBlockPatterns);
			Blocked.HasError())
		{
			ErrorLines.Add(FString::Printf(TEXT("'%s' %s"), *FString(Key.ToView()), *Blocked.GetError()));
			continue;
		}

		if (KeyAccess.Access == ToolsetLibraryPrivate::EKeyAccess::Unchanged)
		{
			OutSetPropertyNames.Add(Property->GetFName());
			continue;
		}

		void* SettingsPropPtr = Property->ContainerPtrToValuePtr<void>(Object);

		TArray<FUnmatchedKey> NestedUnmatchedKeys;
		TArray<FConversionFailure> ConversionFailures;
		FPropertyImportContext Ctx;
		Ctx.Object = Object;
		Ctx.Chain.Add(Property);
		// PropertyPath must be kept parallel to Chain so the path builder includes the
		// top-level property name. Without this seed, nested unmatched-key paths would
		// start one level too shallow (e.g. "doesNotExist" instead of "StructProp.doesNotExist").
		Ctx.PropertyPath = PropertyListing::ToWireKey(Property);
		Ctx.Flags = Flags;
		Ctx.OutUnmatchedKeys = &NestedUnmatchedKeys;
		Ctx.OutConversionFailures = &ConversionFailures;

		const bool bWriteSucceeded =
			ImportPropertyWithNotify(PropertyData->TryGetField(Key), Property, SettingsPropPtr, Ctx);

		AppendNestedFailureLines(ErrorLines, NestedUnmatchedKeys, ConversionFailures);

		if (!bWriteSucceeded)
		{
			// Fall back to a whole-property message only when nothing more specific was recorded -
			// e.g. a null JSON value or an ambiguous container change (which raises its own error),
			// neither of which goes through a leaf JsonDataToProperty call.
			if (NestedUnmatchedKeys.IsEmpty() && ConversionFailures.IsEmpty())
			{
				FString Line = FString::Printf(TEXT("could not set '%s'"), *FString(Key.ToView()));
				if (TSharedPtr<FJsonValue> Exemplar = BuildExemplarJson(Property))
				{
					Line += FString::Printf(TEXT("; expected shape: %s"), *JsonToString(Exemplar.ToSharedRef()));
				}
				ErrorLines.Add(Line);
			}
		}
		else if (NestedUnmatchedKeys.IsEmpty() && ConversionFailures.IsEmpty())
		{
			OutSetPropertyNames.Add(Property->GetFName());
		}
	}

	// Bracketed keys resolve to an element address rather than a top-level FProperty, so they take a
	// separate pass: resolve, then re-enter ImportPropertyWithNotify mid-chain seeded from FResolved.
	for (const FString& Key : SubscriptedKeys)
	{
		// Top-level segment only; per-hop gating is deferred.
		if (const FProperty* LeadingProperty = FindLeadingProperty(ObjectClass, Key))
		{
			const ToolsetLibraryPrivate::FKeyAccess& KeyAccess = KeyAccesses.FindChecked(Key);
			if (ToolsetLibraryPrivate::IsKeyRefused(KeyAccess, Object, Flags))
			{
				ErrorLines.Add(FString::Printf(TEXT("'%s' %s"), *Key, *KeyAccess.Reason));
				continue;
			}
			if (const TValueOrError<void, FString> Blocked = CheckPropertyNotBlocked(Object, LeadingProperty, PropertyBlockPatterns);
				Blocked.HasError())
			{
				ErrorLines.Add(FString::Printf(TEXT("'%s' %s"), *Key, *Blocked.GetError()));
				continue;
			}

			if (KeyAccess.Access == ToolsetLibraryPrivate::EKeyAccess::Unchanged)
			{
				OutSetPropertyNames.Add(FName(*Key));
				continue;
			}
		}

		TValueOrError<PropertyPath::FResolved, FString> Resolved =
			PropertyPath::ResolveOnObject(Object, Key, /*bForWrite=*/true);
		if (Resolved.HasError())
		{
			ErrorLines.Add(FString::Printf(TEXT("'%s' %s"), *Key, *Resolved.GetError()));
			continue;
		}

		const PropertyPath::FResolved& Target = Resolved.GetValue();
		const TSharedPtr<FJsonValue> NewJson = PropertyData->TryGetField(Key);

		// An array value would make JsonDataToProperty write ArrayDim elements starting at
		// LeafAddress, which for a static C-array element is one element in, overrunning the array.
		// A scalar or object value writes exactly that element, so only an array value is refused.
		if (Target.LeafStaticArrayIndex != INDEX_NONE && NewJson.IsValid() && NewJson->Type == EJson::Array)
		{
			ErrorLines.Add(FString::Printf(
				TEXT("'%s' is one element of a fixed-size array; give it a single value, not a JSON "
					"array, or set the whole property to write multiple elements"),
				*Key));
			continue;
		}

		FPropertyImportContext Ctx;
		Ctx.Object = Object;
		Ctx.Chain = Target.Chain;
		Ctx.ElementIndices = Target.ElementIndices;
		Ctx.PropertyPath = Target.Path;
		Ctx.Flags = Flags;

		TArray<FUnmatchedKey> NestedUnmatchedKeys;
		TArray<FConversionFailure> ConversionFailures;
		Ctx.OutUnmatchedKeys = &NestedUnmatchedKeys;
		Ctx.OutConversionFailures = &ConversionFailures;

		const bool bWriteSucceeded =
			ImportPropertyWithNotify(NewJson, Target.LeafProperty, Target.LeafAddress, Ctx);

		AppendNestedFailureLines(ErrorLines, NestedUnmatchedKeys, ConversionFailures);

		if (!bWriteSucceeded)
		{
			// Fall back to a whole-property message only when nothing more specific was recorded,
			// matching the plain-key loop's fallback above.
			if (NestedUnmatchedKeys.IsEmpty() && ConversionFailures.IsEmpty())
			{
				ErrorLines.Add(FString::Printf(TEXT("could not set '%s'"), *Key));
			}
		}
		else if (NestedUnmatchedKeys.IsEmpty() && ConversionFailures.IsEmpty())
		{
			OutSetPropertyNames.Add(FName(*Key));
		}
	}

	// All top-level misses are against the same class, so report them as one line with a single
	// valid-property list (closest-first to the first miss).
	if (!UnknownTopLevelKeys.IsEmpty())
	{
		TArray<FString> Quoted;
		for (const FString& BadKey : UnknownTopLevelKeys)
		{
			// A key the desugar pass synthesised is not one the caller can find in their own
			// request, so it is reported alongside a dotted key they did write that produced it.
			if (const FString* DottedKey = DesugaredTopLevelKeys.Find(BadKey))
			{
				Quoted.Add(FString::Printf(TEXT("'%s' (from '%s')"), *BadKey, **DottedKey));
			}
			else
			{
				Quoted.Add(FString::Printf(TEXT("'%s'"), *BadKey));
			}
		}
		ErrorLines.Add(FString::Printf(
			TEXT("no such %s on %s: %s. Valid properties: %s"),
			UnknownTopLevelKeys.Num() == 1 ? TEXT("property") : TEXT("properties"),
			*ObjectClass->GetName(),
			*FString::Join(Quoted, TEXT(", ")),
			*PropertyListing::SummarizeWireFieldNames(ObjectClass, UnknownTopLevelKeys[0], PropertyListHint)));
	}

	if (!ErrorLines.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetObjectProperties on '%s' (%s): the following properties could not be set:\n  - %s"),
			*Object->GetPathName(), *Object->GetClass()->GetName(),
			*FString::Join(ErrorLines, TEXT("\n  - "))));
		return false;
	}
	return true;
}

bool UToolsetLibrary::ResetObjectProperties(UObject* Object, const TArray<FName>& PropertyNames)
{
	using namespace UE::ToolsetRegistry::Internal;

	if (!Object)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Null object provided"));
		return false;
	}
	// 1. Refuse an object SetObjectProperties would refuse.
	if (!CheckCanEditObject(TEXT("ResetObjectProperties"), Object))
	{
		return false;
	}
	UObject* Archetype = Object->GetArchetype();
	if (!Archetype)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("ResetObjectProperties on '%s' (%s): the object has no archetype to reset to"),
			*Object->GetPathName(), *Object->GetClass()->GetName()));
		return false;
	}
	const bool bTracksOverrides = FOverridableManager::Get().IsEnabled(Object);
	const TArray<FRegexPattern> PropertyBlockPatterns =
		CompilePatterns(GetDefault<UToolsetRegistrySettings>()->SetObjectPropertiesBlockedProperties);

	// 2. Resolve every path on the object and on its archetype before writing anything, so a refused path changes nothing.
	struct FResetTarget
	{
		FName Name;
		FPropertyVisitorPath OverridePath;
		const void* ArchetypeAddress = nullptr;
		bool bRecorded = false;
	};
	TArray<FResetTarget> Targets;
	TArray<FString> ErrorLines;
	for (const FName& PropertyName : PropertyNames)
	{
		const FString NameString = PropertyName.ToString();
		TValueOrError<FResettableProperty, FString> Live = ResolveResettableProperty(Object, NameString, PropertyBlockPatterns);
		if (Live.HasError())
		{
			ErrorLines.Add(FString::Printf(TEXT("'%s' %s"), *NameString, *Live.GetError()));
			continue;
		}
		FResetTarget Target{PropertyName, MoveTemp(Live.GetValue().OverridePath)};
		if (bTracksOverrides)
		{
			// 3. Refuse a path below the property that records the override: resetting it would leave the whole overridden.
			// A record on the object itself, as an object added to an instance carries, names no property, so its values reset.
			bool bInherited = false;
			const EOverriddenPropertyOperation Operation =
				FOverridableManager::Get().GetOverriddenPropertyOperation(Object, Target.OverridePath, &bInherited);
			const FPropertyVisitorPath Overriding = Operation == EOverriddenPropertyOperation::Replace && bInherited ?
				FindOverridingPrefix(Object, Target.OverridePath) : FPropertyVisitorPath();
			if (Overriding.Num() > 0)
			{
				ErrorLines.Add(FString::Printf(TEXT("'%s' has its override recorded on '%s'; reset that property instead"),
					*NameString, *Overriding.ToString()));
				continue;
			}
			Target.bRecorded = Operation != EOverriddenPropertyOperation::None;
		}
		const TValueOrError<PropertyPath::FResolved, FString> OnArchetype = PropertyPath::ResolveOnObject(Archetype, NameString);
		if (OnArchetype.HasError())
		{
			ErrorLines.Add(FString::Printf(TEXT("'%s' has no value to reset to on the archetype '%s': %s"),
				*NameString, *Archetype->GetPathName(), *OnArchetype.GetError()));
			continue;
		}
		Target.ArchetypeAddress = OnArchetype.GetValue().LeafAddress;
		Targets.Add(MoveTemp(Target));
	}

	const FScopedTransaction Transaction(NSLOCTEXT("ToolsetLibrary", "ResetObjectProperties", "Reset Object Properties"), !Targets.IsEmpty());

	// 4. Copy the archetype's value under a ResetToDefault notification, which clears the override instead of recording one.
	// A value that already matches gets no notification, so its override is cleared directly.
	for (const FResetTarget& Target : Targets)
	{
		// A write's notification can reconstruct a component, destroying Object before the remaining properties are reached.
		if (!IsValid(Object))
		{
			ErrorLines.Add(FString::Printf(TEXT("'%s' was not reset: the object was destroyed by an earlier property's change notification"),
				*Target.Name.ToString()));
			continue;
		}
		// Resolved again here: an earlier reset can reallocate a container this property's address was read inside of.
		const TValueOrError<PropertyPath::FResolved, FString> Resolved =
			PropertyPath::ResolveOnObject(Object, Target.Name.ToString());
		if (Resolved.HasError())
		{
			ErrorLines.Add(FString::Printf(TEXT("'%s' was not reset: %s"), *Target.Name.ToString(), *Resolved.GetError()));
			continue;
		}
		const PropertyPath::FResolved& Live = Resolved.GetValue();
		FProperty* LeafProperty = Live.LeafProperty;
		// A path naming a whole fixed-size array resolves to its first element.
		const int32 ElementCount = Live.LeafStaticArrayIndex == INDEX_NONE ? LeafProperty->ArrayDim : 1;
		const int32 ElementSize = LeafProperty->GetElementSize();
		// Compared by content for an instanced sub-object: a reset duplicates it, so its pointer never matches the archetype's.
		const uint32 CompareFlags = LeafProperty->ContainsInstancedObjectProperty() ? PPF_DeepComparison : PPF_None;
		bool bIdentical = true;
		for (int32 Index = 0; Index < ElementCount && bIdentical; ++Index)
		{
			bIdentical = LeafProperty->Identical(static_cast<const uint8*>(Live.LeafAddress) + Index * ElementSize,
				static_cast<const uint8*>(Target.ArchetypeAddress) + Index * ElementSize, CompareFlags);
		}
		if (!bIdentical)
		{
			Object->Modify();
			FPropertyImportContext Context;
			Context.Object = Object;
			Context.Chain = Live.Chain;
			const TUniquePtr<FPropertyAccessChangeNotify> Notify = BuildNotify(Context,
				static_cast<EPropertyChangeType::Type>(EPropertyChangeType::ValueSet | EPropertyChangeType::ResetToDefault),
				Live.ElementIndices);

			// Copied as text only when the value references objects, so the archetype's sub-object lands as the instance's own:
			// exported with no parent it goes by bare name, which the import resolves on Object first. Anything else is copied
			// in binary, as a number's text keeps six decimals.
			TArray<const FStructProperty*> EncounteredStructProperties;
			const bool bCopyAsText = LeafProperty->ContainsObjectReference(EncounteredStructProperties);

			PropertyAccessUtil::EmitPreChangeNotify(Notify.Get(), false);
			for (int32 Index = 0; Index < ElementCount; ++Index)
			{
				const void* ArchetypeElement = static_cast<const uint8*>(Target.ArchetypeAddress) + Index * ElementSize;
				void* LiveElement = static_cast<uint8*>(Live.LeafAddress) + Index * ElementSize;
				if (!bCopyAsText)
				{
					LeafProperty->CopySingleValue(LiveElement, ArchetypeElement);
					continue;
				}
				FString ArchetypeText;
				LeafProperty->ExportText_Direct(ArchetypeText, ArchetypeElement, ArchetypeElement, nullptr, PPF_None);
				if (!LeafProperty->ImportText_Direct(*ArchetypeText, LiveElement, Object, PPF_InstanceSubobjects))
				{
					ErrorLines.Add(FString::Printf(TEXT("'%s' did not accept the archetype's value"), *Target.Name.ToString()));
				}
			}
			PropertyAccessUtil::EmitPostChangeNotify(Notify.Get(), false);
		}
		else if (Target.bRecorded)
		{
			Object->Modify();
			UE::SendClearOverriddenPropertyEvent(Object, Target.OverridePath);
		}
	}

	if (!ErrorLines.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("ResetObjectProperties on '%s' (%s): the following properties could not be reset:\n  - %s"),
			*Object->GetPathName(), *Object->GetClass()->GetName(), *FString::Join(ErrorLines, TEXT("\n  - "))));
		return false;
	}
	return true;
}

TArray<FSoftClassPath> UToolsetLibrary::GetDerivedClasses(UClass* BaseClass)
{
	using namespace UE::ToolsetRegistry::Internal;

	TArray<FSoftClassPath> DerivedClasses;
	if (!BaseClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Null base class provided"));
		return DerivedClasses;
	}
	if (!IsValid(BaseClass))
	{
		RaiseDestroyedError(TEXT("GetDerivedClasses"), BaseClass);
		return DerivedClasses;
	}

	FAssetRegistryModule& AssetRegistryModule =
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();

	TSet<FTopLevelAssetPath> DerivedNames;
	AssetRegistry.GetDerivedClassNames({ BaseClass->GetClassPathName() }, {}, DerivedNames);

	for (const FTopLevelAssetPath& DerivedName : DerivedNames)
	{
		// We ignore skeleton classes (contained in BPs) but consider all other subclasses.
		if (!DerivedName.GetAssetName().ToString().StartsWith(TEXT("SKEL_")))
		{
			FString PathName = DerivedName.ToString();
			DerivedClasses.Add(FSoftClassPath(PathName));
		}
	}
	return DerivedClasses;
}

TArray<UScriptStruct*> UToolsetLibrary::GetDerivedStructs(UScriptStruct* BaseStruct)
{
	using namespace UE::ToolsetRegistry::Internal;

	TArray<UScriptStruct*> DerivedStructs;
	if (!BaseStruct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Null base struct provided"));
		return DerivedStructs;
	}
	if (!IsValid(BaseStruct))
	{
		RaiseDestroyedError(TEXT("GetDerivedStructs"), BaseStruct);
		return DerivedStructs;
	}

	for (TObjectIterator<UScriptStruct> It; It; ++It)
	{
		UScriptStruct* Struct = *It;
		if (Struct != BaseStruct && Struct->IsChildOf(BaseStruct))
		{
			DerivedStructs.Add(Struct);
		}
	}
	return DerivedStructs;
}

bool UToolsetLibrary::UndoTransaction(bool bCanRedo)
{
	if (!GEditor)
	{
		return false;
	}
	// UE59 compat: 5.8's UEditorEngine::UndoTransaction has no context argument (UE6 adds one).
	return GEditor->UndoTransaction(bCanRedo);
}

int32 UToolsetLibrary::GetActiveUndoCount()
{
	if (!GEditor || !GEditor->Trans)
	{
		return 0;
	}
	// Entries above the redo split: total queue length minus the portion
	// that has been undone (and is therefore sitting in the redo half).
	return GEditor->Trans->GetQueueLength() - GEditor->Trans->GetUndoCount();
}

TArray<FString> UToolsetLibrary::GetPluginContentPaths(bool bIncludeEngine)
{
	TArray<FString> Paths;
	for (const TSharedRef<IPlugin>& Plugin : IPluginManager::Get().GetEnabledPlugins())
	{
		// An enabled but explicitly loaded plugin is not mounted until something loads it, so its asset path
		// does not map to a root yet.
		if (!Plugin->CanContainContent() || !Plugin->IsMounted())
		{
			continue;
		}
		// GetLoadedFrom() classifies by origin, not by on-disk location, so plugins pulled in
		// via AdditionalPluginDirectories still classify correctly.
		const bool bUnderProject = Plugin->GetLoadedFrom() == EPluginLoadedFrom::Project;
		const bool bUnderEngine = bIncludeEngine && Plugin->GetLoadedFrom() == EPluginLoadedFrom::Engine;
		if (!bUnderProject && !bUnderEngine)
		{
			continue;
		}
		const FString Mount = Plugin->GetMountedAssetPath();
		if (!Mount.IsEmpty())
		{
			Paths.Add(Mount);
		}
	}
	return Paths;
}

TArray<FString> UToolsetLibrary::GetAssetContentRoots(bool bRequireVisible)
{
	TArray<FString> Roots;
	Roots.Add(FString::Printf(TEXT("/%s/"), *UEditorAssetLibrary::GetProjectRootAssetDirectory()));
	Roots.Append(GetPluginContentPaths(/*bIncludeEngine=*/true));
	if (bRequireVisible)
	{
		Roots.RemoveAll([](const FString& Root) { return !IsPathVisible(Root); });
	}
	return Roots;
}

bool UToolsetLibrary::ValidateAssetPath(const FString& FolderPath, bool bRequireWritable)
{
	FString Error;
	if (!TryValidateAssetPath(FolderPath, bRequireWritable, Error))
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return false;
	}
	return true;
}

bool UToolsetLibrary::TryValidateAssetPath(const FString& FolderPath, bool bRequireWritable, FString& OutError)
{
	using namespace UE::ToolsetRegistry::Internal;

	OutError.Reset();
	FString NormalizedPath;
	if (!TryNormalizeVirtualPath(FolderPath, NormalizedPath))
	{
		OutError = FString::Printf(
			TEXT("FolderPath \"%s\" contains an unresolvable \"..\"."), *FolderPath);
		return false;
	}

	// Test fixtures mount their own sandbox paths, which GetAssetContentRoots doesn't know about.
	FString ResolvedDir;
	if (FPackageName::TryConvertLongPackageNameToFilename(NormalizedPath, ResolvedDir) &&
		FPaths::ConvertRelativePathToFull(ResolvedDir).StartsWith(
			FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir())))
	{
		return true;
	}

	const TArray<FString> ValidRoots = GetAssetContentRoots();
	bool bUnderValidRoot = false;
	for (FString Root : ValidRoots)
	{
		if (Root.EndsWith(TEXT("/")))
		{
			Root.LeftChopInline(1);
		}
		if (NormalizedPath.Equals(Root, ESearchCase::IgnoreCase) ||
			NormalizedPath.StartsWith(Root + TEXT("/"), ESearchCase::IgnoreCase))
		{
			bUnderValidRoot = true;
			break;
		}
	}

	if (!bUnderValidRoot)
	{
		// A project can have well over a hundred valid roots (one per content plugin), so listing
		// all of them makes this message unreadable and, in bulk (e.g. many failing test cases in
		// one run), a very large amount of log text. Show a handful and note how many were omitted.
		constexpr int32 MaxRootsToList = 15;
		FString RootsSummary;
		if (ValidRoots.Num() <= MaxRootsToList)
		{
			RootsSummary = FString::Join(ValidRoots, TEXT(", "));
		}
		else
		{
			TArray<FString> ShownRoots;
			ShownRoots.Append(ValidRoots.GetData(), MaxRootsToList);
			RootsSummary = FString::Printf(
				TEXT("%s, and %d more; look up the writable paths for the full list"),
				*FString::Join(ShownRoots, TEXT(", ")), ValidRoots.Num() - MaxRootsToList);
		}
		OutError = FString::Printf(
			TEXT("FolderPath \"%s\" is outside this project's valid asset roots (%s)."),
			*NormalizedPath, *RootsSummary);
		return false;
	}

	// A UEFN project narrows writability further than "under some project plugin's
	// root" (e.g. to only the plugins owned by the currently open project(s)); this is a no-op
	// when nothing has populated the list, which is the case for a plain .uproject.
	if (bRequireWritable && !IAssetTools::Get().AllPassWritableFolderFilter({ NormalizedPath }))
	{
		OutError = FString::Printf(
			TEXT("FolderPath \"%s\" is not writable in this project."), *NormalizedPath);
		return false;
	}

	return true;
}

bool UToolsetLibrary::IsPathVisible(const FString& Path)
{
	return UE::ToolsetRegistry::IsPathVisible(Path);
}

bool UToolsetLibrary::IsPathWritable(const FString& Path)
{
	using namespace UE::ToolsetRegistry::Internal;

	FString NormalizedPath;
	if (!TryNormalizeVirtualPath(Path, NormalizedPath))
	{
		return false;
	}
	return IAssetTools::Get().AllPassWritableFolderFilter({ NormalizedPath });
}

FString UToolsetLibrary::ResolveAssetPath(const FString& Path)
{
	using namespace UE::ToolsetRegistry::Internal;

	FString NormalizedPath;
	return TryNormalizeVirtualPath(Path, NormalizedPath) ? NormalizedPath : Path;
}

FString UToolsetLibrary::ConvertToVirtualPath(const FString& Path)
{
	return AssetScriptingUtils::ConvertToVirtualPath(Path);
}

