// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetJsonTest.h"

#include "EnumConverterTest.generated.h"


/** Old-style (namespaced) enum so a TEnumAsByte property exercises the FByteProperty path. */
UENUM()
namespace EToolsetJsonByteEnum
{
	enum Type : int
	{
		Alpha,
		Beta,
	};
}

/**
 * meta=(Bitflags) enum: has NO runtime EEnumFlags::Flags (UHT doesn't map the metadata to it), so
 * it's only recognizable as a bitmask in editor builds. There the converter validates it as a
 * bitfield (any combination of defined bits is legal, undefined bits are rejected); in non-editor
 * it can't be told apart from a plain enum and is left to the default importer.
 */
UENUM(meta = (Bitflags))
enum class EToolsetJsonFlags : uint8
{
	None = 0,
	First = 1,
	Second = 2,
	Third = 4 UMETA(Hidden),
};

/**
 * meta=(Bitflags) enum whose ReadWrite entry is a composite (3) with no separate single-bit Read
 * or Write entries: proves a value matching only a composite enumerator's whole value round-trips,
 * rather than failing when export tries to decompose it bit by bit.
 */
UENUM(meta = (Bitflags))
enum class EToolsetJsonBitflagsComposite : uint8
{
	None = 0,
	ReadWrite = 3,
	Execute = 4,
};

// UENUM(Flags) fixture with a signed int32 underlying type; TopBit sets the top bit of that
// width (INT32_MIN).
UENUM(Flags)
enum class EToolsetJsonSignedFlags : int32
{
	None = 0,
	Alpha = 1,
	TopBit = INT32_MIN,
};

/**
 * UENUM(Flags) test fixture. MAX (128) is a distinct bit, so excluding it is meaningful; Epsilon
 * (32) is a real flag declared after MAX and must stay settable. TrailingPadding (64) is the last
 * enumerator, keeping Epsilon off that position, which UEnum::IsValidEnumValueOrBitfield always
 * excludes regardless of build.
 */
UENUM(Flags)
enum class EToolsetJsonRuntimeFlags : uint8
{
	None = 0,
	Alpha = 1,
	Beta = 2,
	Gamma = 4,
	Delta = 8 UMETA(Hidden),
	MAX = 128,
	Epsilon = 32,
	TrailingPadding = 64 UMETA(Hidden),
};

/**
 * Signed enum with a -1 enumerator: GetValueByNameString would return INDEX_NONE (=-1) for it,
 * indistinguishable from "not found", so name import must resolve by index instead.
 */
UENUM()
enum class EToolsetJsonSigned : int8
{
	Invalid = -1,
	Zero = 0,
	One = 1,
};

/**
 * Enum whose DisplayNames differ meaningfully from the identifiers, used to verify DisplayName
 * import acceptance and schema advertisement. Editor-only metadata.
 *
 * MAX is explicit and not last; Alias follows it, sharing Air's value (mirrors EMaterialProperty's
 * MP_LastCustomizedUVs/MP_NumCustomizedUVs after MP_MAX). MAX isn't Hidden, so this exercises the
 * sentinel check specifically.
 */
UENUM()
enum class EToolsetJsonDisplay : uint8
{
	Ground UMETA(DisplayName="Walking"),
	Air UMETA(DisplayName="Flying"),
	Water UMETA(DisplayName="Swimming", Hidden),
	MAX,
	Alias = Air,
};

/**
 * Regression fixture: a value can have more than one holder. VisibleTwinOfHidden shares
 * HiddenEntry's value; VisibleTwinOfMax shares MAX's value. MAX has its own DisplayName so
 * submitting it doesn't resolve via the identifier path first, exercising DisplayName resolution
 * specifically.
 */
UENUM()
enum class EToolsetJsonAliasedValues : uint8
{
	HiddenEntry UMETA(Hidden),
	VisibleTwinOfHidden = HiddenEntry,
	Other,
	MAX UMETA(DisplayName="Sentinel"),
	VisibleTwinOfMax = MAX,
};

/**
 * UENUM(Flags) fixture whose last enumerator (VisibleLast) is real, visible, and has its own
 * DisplayName -- unlike EToolsetJsonRuntimeFlags's Hidden TrailingPadding.
 */
UENUM(Flags)
enum class EToolsetJsonRuntimeFlagsVisibleLast : uint8
{
	None = 0,
	Alpha = 1,
	MAX = 64,
	VisibleLast = 2 UMETA(DisplayName="Final Flag"),
};

/**
 * UENUM(Flags) fixture with an aliased bit (VisibleTwinOfHidden shares HiddenEntry's value) and a
 * real, visible last enumerator (VisibleLast): used to prove settable-alias acceptance and the
 * Flags-specific LastIndex exclusion via the DisplayName and bitfield-string input paths.
 */
UENUM(Flags)
enum class EToolsetJsonRuntimeFlagsAliased : uint8
{
	None = 0,
	HiddenEntry = 1 UMETA(Hidden),
	VisibleTwinOfHidden = 1,
	MAX = 64,
	VisibleLast = 2,
};

/**
 * meta=(Bitflags) fixture whose last enumerator (VisibleLast) is real and visible: proves the
 * Flags-specific LastIndex exclusion does not apply to Bitflags-meta enums, only to runtime
 * UENUM(Flags) ones. MAX is explicit so UHT doesn't append its own sentinel after VisibleLast,
 * which would otherwise be positionally last instead and defeat the point of the fixture.
 */
UENUM(meta = (Bitflags))
enum class EToolsetJsonFlagsVisibleLast : uint8
{
	None = 0,
	First = 1,
	MAX = 64,
	VisibleLast = 2,
};

/**
 * UENUM(Flags) fixture with no common enumerator prefix and an explicitly-named "<EnumName>_MAX"
 * entry (not last), so IndexOfMaxSentinel must find it via the GenerateEnumPrefix()-fallback
 * lookup rather than a bare "MAX" -- exercising that branch for a Flags enum, not just a plain one
 * (EToolsetEditCondMode already covers the plain-enum case).
 */
UENUM(Flags)
enum class EToolsetJsonAutoMaxFlags : uint8
{
	Red = 1,
	Green = 2,
	EToolsetJsonAutoMaxFlags_MAX = 4,
	Blue = 8,
};

/** Enum parameters with awkward defaults, to verify the schema never advertises an unsettable
 *  "default". */
UCLASS(MinimalAPI)
class UToolsetJsonEnumDefaultTestObject : public UObject
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category="ToolsetTest")
	void TestDefaults(
		// Has a settable alias (VisibleTwinOfMax) sharing its value.
		EToolsetJsonAliasedValues TestEnum = EToolsetJsonAliasedValues::MAX,
		// Has no alias here, so there's no settable name to give it.
		EToolsetJsonDisplay TestUnsettableEnum = EToolsetJsonDisplay::MAX,
		// Value/-1 ambiguity in GetValueByNameString.
		EToolsetJsonSigned TestSignedEnum = EToolsetJsonSigned::Invalid) {}

	UFUNCTION(BlueprintCallable, Category="ToolsetTest")
	void TestFlagsDefault(
		// VisibleLast is its only holder and sits last, so only the Flags-specific exclusion
		// (not Hidden) can catch it.
		EToolsetJsonRuntimeFlagsVisibleLast TestFlagsEnum = EToolsetJsonRuntimeFlagsVisibleLast::VisibleLast,
		// HiddenEntry and VisibleTwinOfHidden share a value; the settable alias must be preferred.
		EToolsetJsonRuntimeFlagsAliased TestBitmaskAliasedEnum = EToolsetJsonRuntimeFlagsAliased::VisibleTwinOfHidden) {}
};

/** Scalar and enum properties for wrong-JSON-type and enum import/export tests. */
USTRUCT()
struct FToolsetBScalarStruct
{
	GENERATED_BODY()
	UPROPERTY() bool BoolProp = false;
	UPROPERTY() int32 IntProp = 0;
	UPROPERTY() float FloatProp = 0.f;
	UPROPERTY() FString StrProp;
	UPROPERTY() EToolsetEditCondMode EnumProp = EToolsetEditCondMode::Off;
	UPROPERTY() TEnumAsByte<EToolsetJsonByteEnum::Type> ByteEnumProp = EToolsetJsonByteEnum::Alpha;
	UPROPERTY() EToolsetJsonFlags FlagsProp = EToolsetJsonFlags::None;
	UPROPERTY() EToolsetJsonBitflagsComposite CompositeFlagsProp = EToolsetJsonBitflagsComposite::None;
	UPROPERTY() EToolsetJsonSignedFlags SignedFlagsProp = EToolsetJsonSignedFlags::None;
	UPROPERTY() EToolsetJsonRuntimeFlags RuntimeFlagsProp = EToolsetJsonRuntimeFlags::None;
	UPROPERTY() EToolsetJsonRuntimeFlagsVisibleLast RuntimeFlagsVisibleLastProp = EToolsetJsonRuntimeFlagsVisibleLast::None;
	UPROPERTY() EToolsetJsonRuntimeFlagsAliased RuntimeFlagsAliasedProp = EToolsetJsonRuntimeFlagsAliased::None;
	UPROPERTY() EToolsetJsonFlagsVisibleLast FlagsVisibleLastProp = EToolsetJsonFlagsVisibleLast::None;
	UPROPERTY() EToolsetJsonAutoMaxFlags AutoMaxFlagsProp = EToolsetJsonAutoMaxFlags::Red;
	UPROPERTY() EToolsetJsonSigned SignedProp = EToolsetJsonSigned::Zero;
	UPROPERTY() EToolsetJsonDisplay DisplayProp = EToolsetJsonDisplay::Ground;
	UPROPERTY() EToolsetJsonAliasedValues AliasedValuesProp = EToolsetJsonAliasedValues::Other;
};
