// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Concepts/CharType.h"
#include "String/StringLiteral.h"
#include "Templates/UnrealTemplate.h"

#include <type_traits>

namespace UE::Logging::Private { template <TStringLiteral Lit> struct TLogFieldName; }

/*
 * Compile-time validator for UE_LOGFMT-family format strings.
 *
 * Mirrors the printf-style UE_VALIDATE_FORMAT_STRING (FormatStringSan.h) but for the
 * structured log grammar: `{FieldName}` references with `{{` / `}}` escapes or backtick
 * escapes for the localized variants. Enforces that:
 *   - Braces are balanced and field names match [A-Za-z0-9][A-Za-z0-9_]*.
 *   - Positional calls supply exactly one argument per field reference and the format
 *     string does not repeat a field name.
 *   - Named calls supply unique names and a superset of the names referenced by the format string.
 *   - Named and positional styles are not mixed.
 */

#if UE_VALIDATE_FORMAT_STRINGS

namespace UE::Logging::Private::FmtSan
{

/** Maps a type to its name literal if it is a TLogFieldName specialization. */
template <typename T>
struct TGetFieldName
{
	constexpr static bool bNamed = false;
};

template <TStringLiteral Literal>
struct TGetFieldName<TLogFieldName<Literal>>
{
	constexpr static bool bNamed = true;
	constexpr static TStringLiteral Name = Literal;
};

enum class EFormatType
{
	Standard,
	Localized,
};

/** All status codes the validator can produce. */
enum class EStatus : uint16
{
	Ok,
	#define X(Name, Desc) Name,
	#include "StructuredLogFormatStringSanErrors.inl"
	#undef X
};

/** Loose ceiling for the per-call field count. UE_LOGFMT caps user input at 16 today. */
inline constexpr SIZE_T MaxTrackedFields = 32;

/** Loose ceiling for maximum *average* field name size. */
inline constexpr SIZE_T MaxAvgFieldNameSize = 64;

/** Output of parsing fields from the format string. */
struct FFormatFields
{
	EStatus Status = EStatus::Ok;
	uint16 ErrPos = 0;
	uint16 FieldCount = 0;
	uint16 FieldOffsets[MaxTrackedFields] = {};
	uint16 FieldLengths[MaxTrackedFields] = {};
};

/**
 * Parse a structured log format string in either the standard or localized dialect.
 *
 * Standard: {{ and }} escape the literal brace characters.
 * Localized: `{ and `} escape the literal brace characters.
 *
 * Records the (offset, length) of every referenced field name.
 * Paths into sub-objects (`{Obj/Field}`) and array indexing (`{Arr[0]}`) are rejected with dedicated errors.
 */
template <TStringLiteral Fmt, EFormatType FormatType>
consteval FFormatFields ParseFormat()
{
	FFormatFields Fields;
	const auto Fail = [&Fields](EStatus Status, SIZE_T Pos) -> FFormatFields&
	{
		Fields.Status = Status;
		Fields.ErrPos = static_cast<uint16>(Pos);
		return Fields;
	};

	// Need to test the length to avoid static analysis warnings about the loop being ill-formed.
	if constexpr (const SIZE_T Len = Fmt.Size)
	{
		for (SIZE_T Index = 0; Index < Len;)
		{
			auto Ch = Fmt.Data[Index];

			if constexpr (FormatType == EFormatType::Standard)
			{
				if (Ch == '{' && Fmt.Data[Index + 1] == '{')
				{
					Index += 2;
					continue;
				}
				if (Ch == '}' && Fmt.Data[Index + 1] == '}')
				{
					Index += 2;
					continue;
				}
			}
			else
			{
				if (Ch == '`')
				{
					const auto NextCh = Fmt.Data[Index + 1];
					if (NextCh == '`' || NextCh == '{' || NextCh == '}')
					{
						Index += 2;
						continue;
					}
				}
			}

			if (Ch == '}')
			{
				return Fail(EStatus::UnmatchedClosingBrace, Index);
			}

			if (Ch != '{')
			{
				++Index;
				continue;
			}

			// Start of field reference. Index points at '{'.
			const SIZE_T FieldStartIndex = Index + 1;
			SIZE_T FieldIndex = FieldStartIndex;
			for (;;)
			{
				if (FieldIndex >= Len)
				{
					return Fail(EStatus::UnmatchedOpeningBrace, Index);
				}
				Ch = Fmt.Data[FieldIndex];
				if (Ch == '}')
				{
					if (FieldIndex == FieldStartIndex)
					{
						return Fail(EStatus::EmptyField, FieldStartIndex);
					}
					break;
				}
				if (Ch == '_' && FieldIndex == FieldStartIndex)
				{
					return Fail(EStatus::LeadingUnderscoreInField, FieldStartIndex);
				}
				if (Ch == '/')
				{
					return Fail(EStatus::SubObjectPathNotAllowed, FieldIndex);
				}
				if (Ch == '[')
				{
					return Fail(EStatus::ArrayIndexNotAllowed, FieldIndex);
				}
				const bool bValid = (Ch >= 'A' && Ch <= 'Z') || (Ch >= 'a' && Ch <= 'z') || (Ch >= '0' && Ch <= '9') || Ch == '_';
				if (!bValid)
				{
					return Fail(EStatus::InvalidCharInField, FieldIndex);
				}
				++FieldIndex;
			}

			if (Fields.FieldCount >= MaxTrackedFields)
			{
				return Fail(EStatus::TooManyFields, Index);
			}
			Fields.FieldOffsets[Fields.FieldCount] = static_cast<uint16>(FieldStartIndex);
			Fields.FieldLengths[Fields.FieldCount] = static_cast<uint16>(FieldIndex - FieldStartIndex);
			++Fields.FieldCount;
			Index = FieldIndex + 1;
		}
	}

	return Fields;
}

/** Type-list captured from a parameter pack via decltype(CaptureArgTypes(...)). */
template <typename... ArgTypes>
struct FArgTypeList {};

/** Used only inside decltype. No definition. Captures the static types of a pack without evaluating values. */
template <typename... ArgTypes>
auto CaptureArgTypes(ArgTypes&&...) -> FArgTypeList<std::remove_cv_t<std::remove_reference_t<ArgTypes>>...>;

/** Output of classifying format arguments as fields. */
struct FArgFields
{
	bool bAnyNamed = false;
	bool bAnyPositional = false;
	EStatus Status = EStatus::Ok;
	uint16 FieldCount = 0;
	uint16 FieldOffsets[MaxTrackedFields] = {};
	uint16 FieldLengths[MaxTrackedFields] = {};
	uint16 FieldBufferLen = 0;
	ANSICHAR FieldBuffer[MaxTrackedFields * MaxAvgFieldNameSize] = {};
};

template <typename... ArgTypes> struct TArgumentClassifier;

template <>
struct TArgumentClassifier<>
{
	consteval static void Run(FArgFields&) {}
};

template <typename First, typename... Rest>
struct TArgumentClassifier<First, Rest...>
{
	consteval static void Run(FArgFields& Fields)
	{
		if (Fields.Status != EStatus::Ok)
		{
			return;
		}
		if (Fields.FieldCount >= MaxTrackedFields)
		{
			Fields.Status = EStatus::TooManyFields;
			return;
		}

		if constexpr (TGetFieldName<First>::bNamed)
		{
			constexpr TStringLiteral Name = TGetFieldName<First>::Name;
			if (Fields.FieldBufferLen + Name.Size > UE_ARRAY_COUNT(Fields.FieldBuffer))
			{
				Fields.Status = EStatus::FieldNamesTooLong;
				return;
			}

			Fields.bAnyNamed = true;
			Fields.FieldOffsets[Fields.FieldCount] = static_cast<uint16>(Fields.FieldBufferLen);
			Fields.FieldLengths[Fields.FieldCount] = static_cast<uint16>(Name.Size);
			for (SIZE_T Index = 0; Index < Name.Size; ++Index)
			{
				Fields.FieldBuffer[Fields.FieldBufferLen + Index] = Name.Data[Index];
			}
			Fields.FieldBufferLen += static_cast<uint16>(Name.Size);
			++Fields.FieldCount;

			constexpr int32 RemainingArgs = sizeof...(Rest);
			if constexpr (RemainingArgs == 0)
			{
				Fields.Status = EStatus::UnpairedFieldName;
				return;
			}
			else
			{
				// Skip the value and continue classifying the rest of the arguments.
				SkipValue<Rest...>(Fields);
			}
		}
		else
		{
			Fields.bAnyPositional = true;
			Fields.FieldOffsets[Fields.FieldCount] = 0;
			Fields.FieldLengths[Fields.FieldCount] = 0;
			++Fields.FieldCount;
			TArgumentClassifier<Rest...>::Run(Fields);
		}
	}

private:
	template <typename SkipFirst, typename... SkipRest>
	consteval static void SkipValue(FArgFields& Fields)
	{
		if constexpr (TGetFieldName<SkipFirst>::bNamed)
		{
			Fields.Status = EStatus::UnpairedFieldName;
			return;
		}
		TArgumentClassifier<SkipRest...>::Run(Fields);
	};
};

/** Classify a flat argument-type pack into an array of positional/named fields. */
template <typename... ArgTypes>
consteval FArgFields ClassifyArgs()
{
	FArgFields Fields;
	TArgumentClassifier<ArgTypes...>::Run(Fields);
	return Fields;
}

/** Compare two string views for equality. */
template <CCharType CharTypeA, CCharType CharTypeB>
consteval bool StringsAreEqual(const CharTypeA* DataA, SIZE_T LengthA, const CharTypeB* DataB, SIZE_T LengthB)
{
	if (LengthA != LengthB)
	{
		return false;
	}
	for (SIZE_T Index = 0; Index < LengthA; ++Index)
	{
		if (DataA[Index] != DataB[Index])
		{
			return false;
		}
	}
	return true;
}

/** Return the lower index of any duplicated pair of format field names, or -1. */
template <TStringLiteral Fmt>
consteval int32 FindDuplicateFormatField(const FFormatFields& Fields)
{
	for (uint16 OuterIndex = 0; OuterIndex + 1 < Fields.FieldCount; ++OuterIndex)
	{
		for (uint16 InnerIndex = OuterIndex + 1; InnerIndex < Fields.FieldCount; ++InnerIndex)
		{
			if (StringsAreEqual(Fmt.Data + Fields.FieldOffsets[OuterIndex], Fields.FieldLengths[OuterIndex],
				Fmt.Data + Fields.FieldOffsets[InnerIndex], Fields.FieldLengths[InnerIndex]))
			{
				return OuterIndex;
			}
		}
	}
	return -1;
}

/** Return the lower index of any duplicated pair of arg names, or -1. */
consteval int32 FindDuplicateArgName(const FArgFields& Fields)
{
	for (uint16 OuterFieldIndex = 0; OuterFieldIndex + 1 < Fields.FieldCount; ++OuterFieldIndex)
	{
		if (Fields.FieldLengths[OuterFieldIndex] == 0)
		{
			// Positional arguments have no name to duplicate.
			continue;
		}
		for (uint16 InnerFieldIndex = OuterFieldIndex + 1; InnerFieldIndex < Fields.FieldCount; ++InnerFieldIndex)
		{
			if (StringsAreEqual(
					Fields.FieldBuffer + Fields.FieldOffsets[OuterFieldIndex], Fields.FieldLengths[OuterFieldIndex],
					Fields.FieldBuffer + Fields.FieldOffsets[InnerFieldIndex], Fields.FieldLengths[InnerFieldIndex]))
			{
				return OuterFieldIndex;
			}
		}
	}
	return -1;
}

/** Return true iff any named entry in Fields carries a name matching the given format range. */
template <TStringLiteral Fmt>
consteval bool AnyArgMatchesFormatField(const FArgFields& Fields, SIZE_T Offset, SIZE_T Length)
{
	for (uint16 FieldIndex = 0; FieldIndex < Fields.FieldCount; ++FieldIndex)
	{
		if (StringsAreEqual(
				Fields.FieldBuffer + Fields.FieldOffsets[FieldIndex], Fields.FieldLengths[FieldIndex],
				Fmt.Data + Offset, Length))
		{
			return true;
		}
	}
	return false;
}

/** Return the first format-field index whose name is not present among the args, or -1. */
template <TStringLiteral Fmt>
consteval int FindMissingFormatField(const FFormatFields& FmtFields, const FArgFields& ArgFields)
{
	for (SIZE_T FieldIndex = 0; FieldIndex < FmtFields.FieldCount; ++FieldIndex)
	{
		if (!AnyArgMatchesFormatField<Fmt>(ArgFields, FmtFields.FieldOffsets[FieldIndex], FmtFields.FieldLengths[FieldIndex]))
		{
			return static_cast<int>(FieldIndex);
		}
	}
	return -1;
}

template <TStringLiteral Fmt, EFormatType FormatType, typename ArgTypeList>
struct TValidateLogFmt;

template <TStringLiteral Fmt, EFormatType FormatType, typename... ArgTypes>
struct TValidateLogFmt<Fmt, FormatType, FArgTypeList<ArgTypes...>>
{
	consteval static EStatus Validate()
	{
		constexpr FFormatFields FmtFields = ParseFormat<Fmt, FormatType>();
		if constexpr (FmtFields.Status != EStatus::Ok)
		{
			return FmtFields.Status;
		}

		constexpr FArgFields ArgFields = ClassifyArgs<ArgTypes...>();
		if constexpr (ArgFields.Status != EStatus::Ok)
		{
			return ArgFields.Status;
		}

		if constexpr (ArgFields.bAnyNamed && ArgFields.bAnyPositional)
		{
			return EStatus::MixedNamedAndPositional;
		}

		if constexpr (!ArgFields.bAnyNamed)
		{
			if constexpr (ArgFields.FieldCount != FmtFields.FieldCount)
			{
				return EStatus::FieldCountMismatch;
			}
			else if constexpr (FindDuplicateFormatField<Fmt>(FmtFields) >= 0)
			{
				return EStatus::DuplicateFieldInFormat;
			}
			else
			{
				return EStatus::Ok;
			}
		}
		else
		{
			if constexpr (FindDuplicateArgName(ArgFields) >= 0)
			{
				return EStatus::DuplicateArgName;
			}
			else if constexpr (FindMissingFormatField<Fmt>(FmtFields, ArgFields) >= 0)
			{
				return EStatus::MissingArgForField;
			}
			else
			{
				return EStatus::Ok;
			}
		}
	}
};

/** Trigger a static_assert with the error message corresponding to the status. */
template <EStatus S>
constexpr void Assert()
{
	switch (S)
	{
	case EStatus::Ok: break;
	#define X(Name, Desc) \
	case EStatus::Name: static_assert(S != EStatus::Name, Desc); break;
	#include "StructuredLogFormatStringSanErrors.inl"
	#undef X
	}
}

} // UE::Logging::Private::FmtSan

/**
 * UE_PRIVATE_LOGFMT_SAN_VALIDATE(Format, FormatType, Args...)
 *
 * Validates that Format is well-formed and matches Args... under the structured log grammar.
 * Args... is the post-transformation arg pack which will be TLogFieldName<...>() followed by
 * a value for each named field, or a bare value for each positional field.
 *
 * Uses decltype(CaptureArgTypes(...)) to extract types without ever evaluating the arguments.
 */
#define UE_PRIVATE_LOGFMT_SAN_VALIDATE(Format, FormatType, ...) \
	::UE::Logging::Private::FmtSan::Assert<::UE::Logging::Private::FmtSan::TValidateLogFmt< \
		::UE::TStringLiteral{Format}, FormatType, \
		decltype(::UE::Logging::Private::FmtSan::CaptureArgTypes(__VA_ARGS__))>::Validate()>()

#else // !UE_VALIDATE_FORMAT_STRINGS

#define UE_PRIVATE_LOGFMT_SAN_VALIDATE(Format, FormatType, ...) ((void)0)

#endif
