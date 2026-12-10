// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_LOW_LEVEL_TESTS

#include "Logging/StructuredLogFormatStringSan.h"

#include "Logging/StructuredLog.h"
#include "String/StringLiteral.h"
#include "TestHarness.h"

#if UE_VALIDATE_FORMAT_STRINGS

namespace UE::Logging::Private::FmtSan::Test
{

/**
 * UE_CHECK_LOGFMT_ERR(Err, Format, FormatType, Args...)
 *
 * Probes the validator without triggering its static_assert chain.
 * Yields a constexpr bool that is true when the validator would classify (Format, Args...) as Err.
 * Use this with STATIC_CHECK to exercise every status code at compile time.
 *
 * Pass EStatus::Ok as Err to assert that a call would compile cleanly.
 */
#define UE_CHECK_LOGFMT_ERR(Err, Format, FormatType, ...) \
	(TValidateLogFmt<TStringLiteral{Format}, FormatType, decltype(CaptureArgTypes(__VA_ARGS__))>::Validate() == (Err))

/** A named field with the given literal name. Mirrors UE_PRIVATE_LOGFMT_NAMED_FIELD. */
template <TStringLiteral Lit>
inline constexpr TLogFieldName<Lit> Named{};

TEST_CASE("Core::Logging::StructuredLogFormatStringSan", "[Core][Logging][StructuredLog][SmokeFilter]")
{
	constexpr EFormatType Standard = EFormatType::Standard;
	constexpr EFormatType Localized = EFormatType::Localized;

	// -------------------------------------------------------------------------
	// Ok: Parser + Classification
	// -------------------------------------------------------------------------
	SECTION("Ok — Plain Text and Escapes")
	{
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "plain text, no fields", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "literal {{ and }} braces", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "trailing escape: }}", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "leading escape: {{", Standard));
	}

	SECTION("Ok — Positional")
	{
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "{A}", Standard, 42));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "{A} {B}", Standard, 1, 2));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "{A} {B} {C}", Standard, 1, 2, 3));
		// Field names may start with a digit or be a single character.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "{0}", Standard, 1));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "{X}", Standard, 1));
		// Mid-name digits, underscores, and mixed case.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "{Count123}", Standard, 1));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "{Foo_Bar}", Standard, 1));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, UTF8TEXT("{x_Y_z}"), Standard, 1));
	}

	SECTION("Ok — Named")
	{
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "{A}",     Standard, Named<"A">, 42));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "{A} {B}", Standard, Named<"A">, 1, Named<"B">, 2));
		// Order of named args is irrelevant.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "{A} {B}", Standard, Named<"B">, 2, Named<"A">, 1));
		// Extra named args (not referenced by the format) are allowed.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "{A}",     Standard, Named<"A">, 1, Named<"Extra">, 2));
		// Format references the same name twice which is ok in named mode.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, UTF8TEXT("{A} {A}"), Standard, Named<"A">, 1));
	}

	// -------------------------------------------------------------------------
	// Parse Errors: Ill-Formed Format Strings
	// -------------------------------------------------------------------------
	SECTION("Parse Error — UnmatchedOpeningBrace")
	{
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::UnmatchedOpeningBrace, "trailing {", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::UnmatchedOpeningBrace, "trailing {Name", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::UnmatchedOpeningBrace, "{", Standard));
	}

	SECTION("Parse Error — UnmatchedClosingBrace")
	{
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::UnmatchedClosingBrace, "}", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::UnmatchedClosingBrace, "stray }", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::UnmatchedClosingBrace, "{A}}", Standard, 1));
	}

	SECTION("Parse Error — EmptyField")
	{
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::EmptyField, "{}", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::EmptyField, "leading {}", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::EmptyField, "{} trailing", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::EmptyField, "{A} and {}", Standard, 1));
	}

	SECTION("Parse Error — InvalidCharInField")
	{
		// Space inside a field name terminates the name and is rejected.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::InvalidCharInField, "{Name with space}", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::InvalidCharInField, "{Name@host}", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::InvalidCharInField, "{Name-Dashed}", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::InvalidCharInField, "{Name.Dotted}", Standard));
	}

	SECTION("Parse Error — LeadingUnderscoreInField")
	{
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::LeadingUnderscoreInField, "{_Foo}", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::LeadingUnderscoreInField, "{_}", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::LeadingUnderscoreInField, "{__Double}", Standard));
		// Underscores after the first character are fine.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "{X_}", Standard, 1));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "{X__Y}", Standard, 1));
	}

	SECTION("Parse Error — SubObjectPathNotAllowed")
	{
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::SubObjectPathNotAllowed, "{Obj/Field}", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::SubObjectPathNotAllowed, "{A/B/C}", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::SubObjectPathNotAllowed, "Hello {Obj/Field}!", Standard));
	}

	SECTION("Parse Error — ArrayIndexNotAllowed")
	{
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::ArrayIndexNotAllowed, "{Arr[0]}", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::ArrayIndexNotAllowed, "{Arr[123]}", Standard));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::ArrayIndexNotAllowed, "{X[}", Standard));
	}

	// MaxTrackedFields is 32 today. 33 distinct field references must trigger TooManyFields.
	SECTION("Parse Error — TooManyFields")
	{
		constexpr const ANSICHAR Format33Fields[] =
			"{F00}{F01}{F02}{F03}{F04}{F05}{F06}{F07}"
			"{F08}{F09}{F10}{F11}{F12}{F13}{F14}{F15}"
			"{F16}{F17}{F18}{F19}{F20}{F21}{F22}{F23}"
			"{F24}{F25}{F26}{F27}{F28}{F29}{F30}{F31}"
			"{F32}";
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::TooManyFields, Format33Fields, Standard));
	}

	// MaxTrackedFields (32) * MaxAvgFieldNameSize (64) = 2048 today.
	// ceil(2048 / 70) = 30 fields with 70+ character names should trigger FieldNamesTooLong without TooManyFields.
	SECTION("Parse Error - FieldNamesTooLong")
	{
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::FieldNamesTooLong, "no field references", Standard,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000000">, 0x00,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000001">, 0x01,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000002">, 0x02,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000003">, 0x03,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000004">, 0x04,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000005">, 0x05,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000006">, 0x06,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000007">, 0x07,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000008">, 0x08,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000009">, 0x09,
			Named<"Format000000000000000000000000000000000000000000000000000000000000000000000a">, 0x0a,
			Named<"Format000000000000000000000000000000000000000000000000000000000000000000000b">, 0x0b,
			Named<"Format000000000000000000000000000000000000000000000000000000000000000000000c">, 0x0c,
			Named<"Format000000000000000000000000000000000000000000000000000000000000000000000d">, 0x0d,
			Named<"Format000000000000000000000000000000000000000000000000000000000000000000000e">, 0x0e,
			Named<"Format000000000000000000000000000000000000000000000000000000000000000000000f">, 0x0f,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000010">, 0x10,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000011">, 0x11,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000012">, 0x12,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000013">, 0x13,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000014">, 0x14,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000015">, 0x15,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000016">, 0x16,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000017">, 0x17,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000018">, 0x18,
			Named<"Format0000000000000000000000000000000000000000000000000000000000000000000019">, 0x19,
			Named<"Format000000000000000000000000000000000000000000000000000000000000000000001a">, 0x1a,
			Named<"Format000000000000000000000000000000000000000000000000000000000000000000001b">, 0x1b,
			Named<"Format000000000000000000000000000000000000000000000000000000000000000000001c">, 0x1c,
			Named<"Format000000000000000000000000000000000000000000000000000000000000000000001d">, 0x1d));
	}

	// -------------------------------------------------------------------------
	// Classification Errors
	// -------------------------------------------------------------------------
	SECTION("Classification — FieldCountMismatch (Positional)")
	{
		// 1 format field vs 0 args.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::FieldCountMismatch, "{A}", Standard));
		// 0 format fields vs 1 arg.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::FieldCountMismatch, "no fields", Standard, 1));
		// 2 format fields vs 1 arg.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::FieldCountMismatch, "{A} {B}", Standard, 1));
		// 1 format field vs 2 args.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::FieldCountMismatch, "{A}", Standard, 1, 2));
	}

	SECTION("Classification — DuplicateFieldInFormat (Positional Only)")
	{
		// Positional: format must reference each named slot at most once.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::DuplicateFieldInFormat, "{X} {X}", Standard, 1, 2));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::DuplicateFieldInFormat, "{A} {B} {A}", Standard, 1, 2, 3));
		// Adjacent repeats also caught.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::DuplicateFieldInFormat, "{X}{X}", Standard, 1, 2));
	}

	SECTION("Classification — DuplicateArgName (Named Only)")
	{
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::DuplicateArgName, "{A}", Standard, Named<"A">, 1, Named<"A">, 2));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::DuplicateArgName, "{A} {B}", Standard, Named<"A">, 1, Named<"B">, 2, Named<"A">, 3));
	}

	SECTION("Classification — MissingArgForField (Named)")
	{
		// Named mode: every format-referenced name must appear among the args.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::MissingArgForField, "{Missing}", Standard, Named<"Other">, 1));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::MissingArgForField, "{A} {Missing}", Standard, Named<"A">, 1));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::MissingArgForField, "{A} {B}", Standard, Named<"A">, 1));
	}

	SECTION("Classification — MixedNamedAndPositional")
	{
		// One named arg followed by a positional value.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::MixedNamedAndPositional, "{A} {B}", Standard, Named<"A">, 1, 2));
		// Positional followed by named.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::MixedNamedAndPositional, "{A} {B}", Standard, 1, Named<"B">, 2));
	}

	SECTION("Classification — UnpairedFieldName")
	{
		// A TLogFieldName at the tail of the arg pack with nothing after it.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::UnpairedFieldName, "{A}", Standard, Named<"A">));
		// First arg is a valid (Name, Value) pair; second is a dangling name.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::UnpairedFieldName, "{A} {B}", Standard, Named<"A">, 1, Named<"B">));
		// Two TLogFieldName in a row at the tail -- the first has no paired value.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::UnpairedFieldName, "{A} {B}", Standard, Named<"A">, Named<"B">));
		// Two TLogFieldName in a row in the middle -- the first has no paired value.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::UnpairedFieldName, "{A} {B}", Standard, Named<"A">, Named<"B">, 2));
		// Three TLogFieldName in a row -- the first has no paired value.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::UnpairedFieldName, "{A} {B} {C}", Standard, Named<"A">, Named<"B">, Named<"C">, 3));
	}

	// -------------------------------------------------------------------------
	// Localized dialect
	// -------------------------------------------------------------------------
	SECTION("Localized — Ok")
	{
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "", Localized));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "plain text", Localized));
		// Backtick escapes literal `, {, }.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "`{Foo`}", Localized));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "``backtick", Localized));
		// Field references work the same as the standard dialect.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "{Name}", Localized, Named<"Name">, 1));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::Ok, "Loading `{`} {File}", Localized, Named<"File">, 1));
	}

	SECTION("Localized — Invalid Escapes: {{ and }}")
	{
		// `{{` opens a field whose first char is '{', which is not in the valid name set.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::InvalidCharInField, "{{Foo}}", Localized));
		// A bare `}` outside a field reference is unmatched.
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::UnmatchedClosingBrace, "}}", Localized));
	}

	SECTION("Localized — Classification")
	{
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::FieldCountMismatch, "{A}", Localized));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::MissingArgForField, "{A}", Localized, Named<"B">, 1));
		STATIC_CHECK(UE_CHECK_LOGFMT_ERR(EStatus::MixedNamedAndPositional, "{A} {B}", Localized, Named<"A">, 1, 2));
	}
}

} // UE::Logging::Private::FmtSan::Test

#endif // UE_VALIDATE_FORMAT_STRINGS
#endif // WITH_LOW_LEVEL_TESTS
