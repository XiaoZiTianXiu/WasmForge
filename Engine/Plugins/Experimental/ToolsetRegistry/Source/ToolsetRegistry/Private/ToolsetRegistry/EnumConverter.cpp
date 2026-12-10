// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EnumConverter.h"

#include "Dom/JsonValue.h"
#include "JsonSchema/JsonSchemaGenerator.h"
#include "Math/UnrealMathUtility.h"
#include "ToolsetRegistry/RaiseScriptError.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

namespace UE::ToolsetRegistry
{
	namespace
	{
		// Returns the UEnum backing an enum property (FEnumProperty or an enum-typed FByteProperty),
		// or nullptr for any other property.
		const UEnum* GetPropertyEnum(const FProperty* Property)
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

		// The numeric property to write the resolved enum value through: the underlying property for
		// an FEnumProperty, or the FByteProperty itself (which is an FNumericProperty).
		FNumericProperty* GetEnumUnderlyingNumeric(FProperty* Property)
		{
			if (FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
			{
				return EnumProperty->GetUnderlyingProperty();
			}
			return CastField<FByteProperty>(Property);
		}

		// Index of the enum's MAX sentinel entry, found by name (not position), or INDEX_NONE if
		// none.
		int32 IndexOfMaxSentinel(const UEnum* Enum)
		{
			int32 Index = Enum->GetIndexByName(*Enum->GenerateFullEnumName(TEXT("MAX")), EGetByNameFlags::CaseSensitive);
			if (Index == INDEX_NONE)
			{
				Index = Enum->GetIndexByName(
					*Enum->GenerateFullEnumName(*(Enum->GenerateEnumPrefix() + TEXT("_MAX"))),
					EGetByNameFlags::CaseSensitive);
			}
			return Index;
		}

		// Whether the enumerator at Index is marked UMETA(Hidden) -- an editor-only convention for a
		// value that is not user-selectable (excluded from combo boxes). Hidden is WITH_METADATA
		// metadata, so this is always false in non-editor builds (where it can't be detected).
		bool IsHiddenEnumerator(const UEnum* Enum, int32 Index)
		{
#if WITH_METADATA
			return Enum->HasMetaData(TEXT("Hidden"), Index);
#else
			return false;
#endif
		}

		// Whether the enumerator at Index should never be advertised or accepted: the MAX sentinel
		// (by index, at MaxIndex), Hidden, or -- for a runtime Flags enum -- the positionally-last
		// enumerator, matching UEnum::IsValidEnumValueOrBitfield's own blind spot.
		bool IsExcludedIndex(const UEnum* Enum, int32 Index, int32 MaxIndex)
		{
			const int32 LastIndex = Enum->HasAnyEnumFlags(EEnumFlags::Flags) ? Enum->NumEnums() - 1 : INDEX_NONE;
			return Index == MaxIndex || Index == LastIndex || IsHiddenEnumerator(Enum, Index);
		}

		// Scans every index since a value can have more than one holder. Only meaningful for a
		// single value, not a bit combination -- a Flags enum's combined values can match no single
		// enumerator.
		int32 FindSettableIndexForValue(const UEnum* Enum, int64 Value)
		{
			const int32 MaxIndex = IndexOfMaxSentinel(Enum);
			const int32 Num = Enum->NumEnums();
			for (int32 Index = 0; Index < Num; ++Index)
			{
				if (Enum->GetValueByIndex(Index) == Value && !IsExcludedIndex(Enum, Index, MaxIndex))
				{
					return Index;
				}
			}
			return INDEX_NONE;
		}

		// Whether Value has no settable holder.
		bool IsUnsettableValue(const UEnum* Enum, int64 Value)
		{
			return FindSettableIndexForValue(Enum, Value) == INDEX_NONE;
		}

		// "0=Off, 1=On" for rejection messages, skipping excluded enumerators.
		FString ValidValues(const UEnum* Enum)
		{
			FString Result;
			const int32 MaxIndex = IndexOfMaxSentinel(Enum);
			const int32 Num = Enum->NumEnums();
			for (int32 Index = 0; Index < Num; ++Index)
			{
				if (IsExcludedIndex(Enum, Index, MaxIndex))
				{
					continue;
				}
				Result += FString::Printf(TEXT("%s%lld=%s"),
					Result.IsEmpty() ? TEXT("") : TEXT(", "),
					Enum->GetValueByIndex(Index), *Enum->GetAuthoredNameStringByIndex(Index));
			}
			return Result;
		}

		// "Identifier = \"DisplayName\"" for enumerators whose DisplayName differs meaningfully from
		// the identifier, skipping excluded ones -- this converter's own value list, not
		// JsonSchemaGeneratorEditor's unfiltered default (which only skips the _MAX sentinel).
		FString SettableDisplayNameList(const UEnum* Enum, int32 MaxIndex)
		{
			FString Result;
			const int32 Num = Enum->NumEnums();
			for (int32 Index = 0; Index < Num; ++Index)
			{
				if (IsExcludedIndex(Enum, Index, MaxIndex))
				{
					continue;
				}
				const FString Id = Enum->GetAuthoredNameStringByIndex(Index);
				FString Display = Enum->GetDisplayNameTextByIndex(Index).ToString();
#if !WITH_EDITOR && WITH_METADATA
				if (Enum->HasMetaData(TEXT("DisplayName"), Index))
				{
					Display = Enum->GetMetaData(TEXT("DisplayName"), Index);
				}
#endif
				if (Display == Id || Display == FName::NameToDisplayString(Id, false))
				{
					continue;
				}
				Result += FString::Printf(TEXT("%s%s = \"%s\""),
					Result.IsEmpty() ? TEXT("") : TEXT(", "), *Id, *Display);
			}
			return Result;
		}

		// Whether Enum should be parsed and validated as a bitmask: a runtime UENUM(Flags) enum
		// (recognized in every build) or a UENUM(meta=(Bitflags)) enum (recognized only where
		// WITH_METADATA is set, e.g. not in Test/Shipping builds). Checked independently: plenty
		// of engine enums carry meta=(Bitflags) alone, with no Flags specifier at all.
		bool IsBitmaskEnum(const UEnum* Enum)
		{
#if WITH_METADATA
			return Enum->HasAnyEnumFlags(EEnumFlags::Flags) || Enum->HasMetaData(TEXT("Bitflags"));
#else
			return Enum->HasAnyEnumFlags(EEnumFlags::Flags);
#endif
		}

		// One term covering part of a bitmask value: which enumerator, and whether it's settable.
		struct FBitfieldTerm
		{
			int32 Index = INDEX_NONE;
			bool bSettable = false;
		};

		// One enumerator eligible as a bitmask term: its index and value.
		struct FBitfieldCandidate
		{
			int32 Index = INDEX_NONE;
			uint64 Value = 0;
		};

		// Backtracking cover search over Candidates (sorted ascending by value, already filtered to
		// exactly the pool this search should draw from). FailedRemainders memoizes dead states, so
		// the same set of removed terms in a different order isn't re-explored from scratch.
		bool TryCoverRemainder(
			const TArray<FBitfieldCandidate>& Candidates, uint64 Remaining, TArray<int32>& OutIndices,
			TSet<uint64>& FailedRemainders)
		{
			if (Remaining == 0)
			{
				return true;
			}
			if (FailedRemainders.Contains(Remaining))
			{
				return false;
			}

			auto Fits = [Remaining](const FBitfieldCandidate& Candidate)
			{
				return (Remaining & Candidate.Value) == Candidate.Value;
			};
			auto TryCandidate = [Remaining, &Candidates, &OutIndices, &FailedRemainders](
				const FBitfieldCandidate& Candidate)
			{
				OutIndices.Add(Candidate.Index);
				if (TryCoverRemainder(Candidates, Remaining & ~Candidate.Value, OutIndices, FailedRemainders))
				{
					return true;
				}
				OutIndices.Pop();
				return false;
			};

			// An exact match wins outright (e.g. ReadWrite=3 over its disjoint bits), tried first.
			for (const FBitfieldCandidate& Candidate : Candidates)
			{
				if (Candidate.Value == Remaining && Fits(Candidate) && TryCandidate(Candidate))
				{
					return true;
				}
			}
			for (const FBitfieldCandidate& Candidate : Candidates)
			{
				if (Candidate.Value != Remaining && Fits(Candidate) && TryCandidate(Candidate))
				{
					return true;
				}
			}

			FailedRemainders.Add(Remaining);
			return false;
		}

		// Covers Value with Enum's own declared values, preferring an all-settable cover when one
		// exists over one that requires an excluded term.
		bool CoverValueWithTerms(const UEnum* Enum, int64 Value, TArray<FBitfieldTerm>& OutTerms)
		{
			const uint64 Remaining = static_cast<uint64>(Value);
			const int32 MaxIndex = IndexOfMaxSentinel(Enum);

			// Partitioned once per call rather than re-testing IsExcludedIndex() per candidate at
			// every search state -- its result doesn't depend on Remaining.
			TArray<FBitfieldCandidate> SettableCandidates;
			TArray<FBitfieldCandidate> AllCandidates;
			const int32 Num = Enum->NumEnums();
			for (int32 Index = 0; Index < Num; ++Index)
			{
				const uint64 EnumValue = static_cast<uint64>(Enum->GetValueByIndex(Index));
				if (EnumValue == 0)
				{
					continue;
				}
				AllCandidates.Add({Index, EnumValue});
				if (!IsExcludedIndex(Enum, Index, MaxIndex))
				{
					SettableCandidates.Add({Index, EnumValue});
				}
			}
			auto ByValue = [](const FBitfieldCandidate& A, const FBitfieldCandidate& B) { return A.Value < B.Value; };
			SettableCandidates.Sort(ByValue);
			AllCandidates.Sort(ByValue);

			TArray<int32> Indices;
			TSet<uint64> FailedRemainders;
			if (!TryCoverRemainder(SettableCandidates, Remaining, Indices, FailedRemainders))
			{
				Indices.Reset();
				FailedRemainders.Reset();
				if (!TryCoverRemainder(AllCandidates, Remaining, Indices, FailedRemainders))
				{
					return false;
				}
			}
			for (int32 Index : Indices)
			{
				OutTerms.Add({Index, !IsExcludedIndex(Enum, Index, MaxIndex)});
			}
			return true;
		}

		// Whether Value decomposes entirely into settable terms -- covering zero requires its own
		// settable holder rather than vacuously succeeding with no terms.
		bool DecomposesIntoSettableTerms(const UEnum* Enum, int64 Value)
		{
			if (Value == 0)
			{
				return FindSettableIndexForValue(Enum, 0) != INDEX_NONE;
			}
			TArray<FBitfieldTerm> Terms;
			if (!CoverValueWithTerms(Enum, Value, Terms))
			{
				return false;
			}
			for (const FBitfieldTerm& Term : Terms)
			{
				if (!Term.bSettable)
				{
					return false;
				}
			}
			return true;
		}

		// Composes Value into "A | B" authored-name text. Doesn't require a settable holder per
		// term, so a Hidden-only value still gets a name (e.g. for exporting native-set data) --
		// but that name isn't guaranteed to re-import: DecomposesIntoSettableTerms rejects an
		// all-Hidden term set. Raises a script error and returns an empty string, rather than
		// silently truncating, if Value can't be expressed as any combination of Enum's declared
		// values.
		FString ComposeBitfieldAuthoredNameString(const UEnum* Enum, int64 Value)
		{
			if (Value == 0)
			{
				const int32 SettableIndex = FindSettableIndexForValue(Enum, 0);
				const int32 Index = SettableIndex != INDEX_NONE ? SettableIndex : Enum->GetIndexByValue(0);
				if (Index == INDEX_NONE)
				{
					UE::ToolsetRegistry::RaiseScriptError(FString::Printf(
						TEXT("0 is not a valid value for enum %s: no enumerator represents zero."),
						*Enum->GetName()));
					return FString();
				}
				return Enum->GetAuthoredNameStringByIndex(Index);
			}

			TArray<FBitfieldTerm> Terms;
			if (!CoverValueWithTerms(Enum, Value, Terms))
			{
				UE::ToolsetRegistry::RaiseScriptError(FString::Printf(
					TEXT("%lld is not a valid value for enum %s: no combination of its declared values covers it."),
					Value, *Enum->GetName()));
				return FString();
			}

			FString Result;
			for (const FBitfieldTerm& Term : Terms)
			{
				Result += FString::Printf(TEXT("%s%s"), Result.IsEmpty() ? TEXT("") : TEXT(" | "),
					*Enum->GetAuthoredNameStringByIndex(Term.Index));
			}
			return Result;
		}

		// Whether Value is acceptable: for a bitmask enum, whether it decomposes into settable
		// terms; for a plain enum, accepted if any holder of Value is neither the MAX sentinel nor
		// Hidden.
		bool IsAcceptableEnumValue(const UEnum* Enum, int64 Value)
		{
			if (IsBitmaskEnum(Enum))
			{
				return DecomposesIntoSettableTerms(Enum, Value);
			}
			return Enum->IsValidEnumValue(Value) && !IsUnsettableValue(Enum, Value);
		}

		// Index of the enumerator whose editor-facing DisplayName matches Input (case-insensitive),
		// or INDEX_NONE if none. Resolving by index (not value) keeps a legitimately -1-valued
		// enumerator distinguishable from "not found". Doesn't exclude the MAX sentinel itself,
		// since settability is decided later, by the resolved value. First match wins on the rare
		// duplicate-DisplayName collision.
		int32 IndexByDisplayName(const UEnum* Enum, const FString& Input)
		{
			const int32 Num = Enum->NumEnums();
			for (int32 Index = 0; Index < Num; ++Index)
			{
				FString Display = Enum->GetDisplayNameTextByIndex(Index).ToString();
#if !WITH_EDITOR && WITH_METADATA
				if (Enum->HasMetaData(TEXT("DisplayName"), Index))
				{
					Display = Enum->GetMetaData(TEXT("DisplayName"), Index);
				}
#endif
				if (Input.Equals(Display, ESearchCase::IgnoreCase))
				{
					return Index;
				}
			}
			return INDEX_NONE;
		}

		// Resolves a "|"-joined bitfield string to a settable value: each token is looked up by
		// index, not value, so a legitimate combined value of -1 isn't mistaken for an unresolved
		// token. Falls back to the full decomposition search only when a token's own value isn't
		// individually settable (e.g. an excluded composite reachable via unrelated settable bits).
		bool TryResolveBitfieldValue(const UEnum* Enum, const FString& Input, int64& OutValue)
		{
			TArray<FString> Tokens;
			Input.ParseIntoArray(Tokens, TEXT("|"), /*InCullEmpty=*/true);
			if (Tokens.IsEmpty())
			{
				return false;
			}

			int64 Value = 0;
			bool bAllSettable = true;
			for (FString& Token : Tokens)
			{
				Token.TrimStartAndEndInline();
				int32 Index = Enum->GetIndexByNameString(Token, EGetByNameFlags::CheckAuthoredName);
				if (Index == INDEX_NONE)
				{
					Index = IndexByDisplayName(Enum, Token);
				}
				if (Index == INDEX_NONE)
				{
					return false;
				}
				const int64 TokenValue = Enum->GetValueByIndex(Index);
				Value |= TokenValue;
				bAllSettable &= !IsUnsettableValue(Enum, TokenValue);
			}
			if (!bAllSettable && !DecomposesIntoSettableTerms(Enum, Value))
			{
				return false;
			}
			OutValue = Value;
			return true;
		}
	}

	FString FToolsetEnumConverter::GetName() const
	{
		static FString Name(TEXT("EnumConverter"));
		return Name;
	}

	bool FToolsetEnumConverter::CanConvertProperty(TNotNull<const FProperty*> Property)
	{
		const UEnum* Enum = GetPropertyEnum(Property);
		if (!Enum)
		{
			return false;
		}
		// Validate any enum we can classify. UENUM(Flags) sets a runtime flag (visible in every
		// build), so those are validated everywhere (as bitfields). UENUM(meta=(Bitflags)) sets only
		// editor metadata (UHT never maps it to the runtime flag), so in non-editor a non-Flags enum
		// can't be told apart from a plain one -- skip it there and leave the value to the default
		// importer rather than risk rejecting a valid bitmask combination.
		if (Enum->HasAnyEnumFlags(EEnumFlags::Flags))
		{
			return true;
		}
#if WITH_METADATA
		return true;
#else
		return false;
#endif
	}

	TSharedPtr<FJsonObject> FToolsetEnumConverter::PropertyToJsonSchema(
		TNotNull<const FProperty*> Property)
	{
		// Delegate to the engine default enum schema (a name-based string enum whose values are the
		// authored identifiers). A plain filter (no custom callback) prevents recursing back into
		// this converter.
		FJsonSchemaPropertyFilter Filter;
		TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Property, Filter);

		// The plain filter above still fetches editor metadata for this property (description,
		// min/max, and any Blueprint-authored default) as a side effect, computed via a generic,
		// unfiltered fallback rather than a settability check. "default" is this converter's own,
		// separate responsibility; drop whatever this pass picked up so it can't leak an unfiltered
		// value into the caller's merged schema.
		if (Schema.IsValid())
		{
			Schema->RemoveField(TEXT("default"));
		}

		const UEnum* Enum = GetPropertyEnum(Property);
		if (!Enum || !Schema.IsValid())
		{
			return Schema;
		}
		const int32 MaxIndex = IndexOfMaxSentinel(Enum);

		// Drop excluded enumerators from the advertised value list. The engine's shared generator
		// emits every authored name; filtering is kept local to this converter.
		const TArray<TSharedPtr<FJsonValue>>* EnumArray = nullptr;
		if (Schema->TryGetArrayField(TEXT("enum"), EnumArray))
		{
			TArray<TSharedPtr<FJsonValue>> Filtered;
			for (const TSharedPtr<FJsonValue>& Entry : *EnumArray)
			{
				const int32 Index = Enum->GetIndexByNameString(
					Entry->AsString(), EGetByNameFlags::CheckAuthoredName);
				if (Index == INDEX_NONE || !IsExcludedIndex(Enum, Index, MaxIndex))
				{
					Filtered.Add(Entry);
				}
			}
			Schema->SetArrayField(TEXT("enum"), Filtered);
		}

		// Replace the generic pass's unfiltered "Value display names: ..." clause, if any, with
		// this converter's own filtered version.
		FString Description;
		if (Schema->TryGetStringField(TEXT("description"), Description))
		{
			static const FString DisplayNamesMarker = TEXT("Value display names: ");
			const int32 MarkerIndex = Description.Find(DisplayNamesMarker);
			if (MarkerIndex != INDEX_NONE)
			{
				Description.LeftInline(MarkerIndex);
				Description.TrimEndInline();
				const FString DisplayNames = SettableDisplayNameList(Enum, MaxIndex);
				if (!DisplayNames.IsEmpty())
				{
					Description += FString::Printf(TEXT("%s%s%s."),
						Description.IsEmpty() ? TEXT("") : TEXT(" "), *DisplayNamesMarker, *DisplayNames);
				}
				Schema->SetStringField(TEXT("description"), Description);
			}
		}

		return Schema;
	}

	TSharedPtr<FJsonValue> FToolsetEnumConverter::PropertyToDefault(
		TNotNull<const FProperty*> Property, const FString& DefaultString)
	{
		// Emits the default as its enumerator's authored name, preferring a settable holder's name
		// over the MAX sentinel's or a Hidden entry's own name. Resolves by index rather than by a
		// value-returning lookup, so a name that legitimately resolves to -1 isn't mistaken for an
		// unknown one. Returns an invalid pointer (caller omits "default") when the value has no
		// settable name.
		const UEnum* Enum = GetPropertyEnum(Property);
		if (!Enum)
		{
			return MakeShared<FJsonValueString>(DefaultString);
		}

		if (IsBitmaskEnum(Enum))
		{
			// A bitmask default may be a single name or an "A | B" combo, resolved as a bitfield
			// rather than a single enumerator name.
			int64 Value = 0;
			if (TryResolveBitfieldValue(Enum, DefaultString, Value))
			{
				const FString Composed = ComposeBitfieldAuthoredNameString(Enum, Value);
				if (Composed.IsEmpty())
				{
					return nullptr;
				}
				return MakeShared<FJsonValueString>(Composed);
			}
			return nullptr;
		}

		const int32 NameIndex = Enum->GetIndexByNameString(DefaultString, EGetByNameFlags::CheckAuthoredName);
		if (NameIndex != INDEX_NONE)
		{
			const int64 Value = Enum->GetValueByIndex(NameIndex);
			const int32 SettableIndex = FindSettableIndexForValue(Enum, Value);
			if (SettableIndex != INDEX_NONE)
			{
				return MakeShared<FJsonValueString>(Enum->GetAuthoredNameStringByIndex(SettableIndex));
			}
			return nullptr;
		}
		// DefaultString doesn't resolve to any enumerator name; it can't be a member of the
		// schema's filtered "enum" array either, so advertising it as "default" would violate the
		// schema's own constraint. Omit it instead of echoing an unresolvable value.
		return nullptr;
	}

	TSharedPtr<FJsonValue> FToolsetEnumConverter::PropertyToJsonData(
		TNotNull<FProperty*> Property, const void* Value)
	{
		// A bitmask enum emits the "A | B" authored-name bitfield string so a bit combination
		// round-trips; every other enum returns null to fall back to the default enum export (the
		// enumerator name string).
		const UEnum* Enum = GetPropertyEnum(Property);
		if (Enum && IsBitmaskEnum(Enum))
		{
			const FNumericProperty* Underlying = GetEnumUnderlyingNumeric(Property);
			// A bitmask enum here is always an FEnumProperty or enum FByteProperty, so the underlying
			// numeric is non-null; guard the deref defensively and fall back to the default enum export
			// rather than crash if that ever changes.
			if (!ensure(Underlying))
			{
				return nullptr;
			}
			return MakeShared<FJsonValueString>(
				ComposeBitfieldAuthoredNameString(Enum, Underlying->GetSignedIntPropertyValue(Value)));
		}
		return nullptr;
	}

	FToolsetJsonImportResult FToolsetEnumConverter::JsonDataToProperty(
		const TSharedPtr<FJsonValue>& JsonValue, TNotNull<FProperty*> Property,
		void* OutValue, const FToolsetJsonImportContext& Context)
	{
		const UEnum* Enum = GetPropertyEnum(Property);
		FNumericProperty* Underlying = GetEnumUnderlyingNumeric(Property);
		if (!Enum || !Underlying || !JsonValue.IsValid())
		{
			return FToolsetJsonImportResult::Rejected(FString::Printf(
				TEXT("Could not import an enum value for property '%s'."), *Property->GetName()));
		}

		int64 EnumValue = 0;
		if (JsonValue->Type == EJson::String)
		{
			const FString StringValue = JsonValue->AsString();
			bool bResolved = false;
			if (IsBitmaskEnum(Enum))
			{
				// A bitmask enum's string import accepts the "A | B" bitfield syntax as well as
				// single names; TryResolveBitfieldValue already confirms the result is settable,
				// so there's nothing left to range-validate below.
				if (TryResolveBitfieldValue(Enum, StringValue, EnumValue))
				{
					check(IsAcceptableEnumValue(Enum, EnumValue));
					Underlying->SetIntPropertyValue(OutValue, EnumValue);
					return FToolsetJsonImportResult::Imported();
				}
			}
			else
			{
				// Resolve by index, not value: GetValueByNameString returns INDEX_NONE both for an
				// unknown name and for a name that legitimately resolves to the value -1, so it can't
				// tell them apart. CheckAuthoredName matches the authored (display) names the schema
				// and export use, so Blueprint (UUserDefinedEnum) names round-trip like the default.
				const int32 NameIndex = Enum->GetIndexByNameString(
					StringValue, EGetByNameFlags::CheckAuthoredName);
				if (NameIndex != INDEX_NONE)
				{
					EnumValue = Enum->GetValueByIndex(NameIndex);
					bResolved = true;
				}
			}

			// Fall back to an editor-facing DisplayName so a user can refer to a value by the label
			// they see in the UI (the schema advertises meaningfully-different ones). Resolved by index
			// to stay distinct from a -1-valued enumerator.
			if (!bResolved)
			{
				const int32 DisplayIndex = IndexByDisplayName(Enum, StringValue);
				if (DisplayIndex != INDEX_NONE)
				{
					EnumValue = Enum->GetValueByIndex(DisplayIndex);
					bResolved = true;
				}
			}

			if (!bResolved)
			{
				return FToolsetJsonImportResult::Rejected(FString::Printf(
					TEXT("'%s' is not a valid value for enum %s. Valid values: %s"),
					*StringValue, *Enum->GetName(), *ValidValues(Enum)));
			}
		}
		else if (JsonValue->Type == EJson::Number)
		{
			// FJsonValue stores every number as a double. Reject a fractional value (avoids silent
			// truncation, e.g. 1.9 -> 1) and an out-of-int64-range value (e.g. 1e300 is
			// integer-valued but casting it to int64 is undefined behavior). 2^63 is the first
			// double above INT64_MAX.
			const double Number = JsonValue->AsNumber();
			constexpr double Int64Limit = 9223372036854775808.0;
			if (Number != FMath::TruncToDouble(Number) || Number >= Int64Limit || Number < -Int64Limit)
			{
				return FToolsetJsonImportResult::Rejected(FString::Printf(
					TEXT("%s is not a valid value for enum %s. Valid values: %s"),
					*FString::SanitizeFloat(Number), *Enum->GetName(), *ValidValues(Enum)));
			}
			EnumValue = static_cast<int64>(Number);
		}
		else
		{
			return FToolsetJsonImportResult::Rejected(FString::Printf(
				TEXT("Expected a string or number for enum %s on property '%s'."),
				*Enum->GetName(), *Property->GetName()));
		}

		// Range-validate: bitmask semantics for Flags/Bitflags enums, or for a plain enum, accept if
		// any holder of the value isn't the MAX sentinel or Hidden.
		if (!IsAcceptableEnumValue(Enum, EnumValue))
		{
			return FToolsetJsonImportResult::Rejected(FString::Printf(
				TEXT("%lld is not a valid value for enum %s. Valid values: %s"),
				EnumValue, *Enum->GetName(), *ValidValues(Enum)));
		}

		Underlying->SetIntPropertyValue(OutValue, EnumValue);
		return FToolsetJsonImportResult::Imported();
	}
}
