// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "UAFBindableBitfieldTestTypes.generated.h"

// Sub-property source for bindable bool tests: bitfield bools whose bit masks differ from a native
// bool, in both uint8 and uint32 storage units.
USTRUCT(meta = (Hidden))
struct FUAFBitfieldBoolTestStruct
{
	GENERATED_BODY()

	UPROPERTY()
	uint8 bLow : 1 = false;

	UPROPERTY()
	uint8 bMid : 1 = false;

	UPROPERTY()
	uint8 bHigh : 1 = false;

	UPROPERTY()
	uint32 bWide0 : 1 = false;

	UPROPERTY()
	uint32 bWide1 : 1 = false;

	UPROPERTY()
	uint32 bWide2 : 1 = false;

	UPROPERTY()
	uint32 bWide3 : 1 = false;

	UPROPERTY()
	uint32 bWide4 : 1 = false;

	UPROPERTY()
	uint32 bWide5 : 1 = false;

	UPROPERTY()
	uint32 bWide6 : 1 = false;

	UPROPERTY()
	uint32 bWide7 : 1 = false;

	UPROPERTY()
	uint32 bWide8 : 1 = false;

	// Bit 9 of a uint32 storage unit: reflection addresses its byte (the unit's second) with mask 0x02
	UPROPERTY()
	uint32 bWide9 : 1 = false;
};

// Sub-property source for integer bindables: members narrower than int32, signed and unsigned.
USTRUCT(meta = (Hidden))
struct FUAFNarrowIntTestStruct
{
	GENERATED_BODY()

	UPROPERTY()
	int8 SignedByte = 0;

	UPROPERTY()
	int16 SignedShort = 0;

	UPROPERTY()
	uint8 UnsignedByte = 0;
};

// Sub-property source for integer <-> floating point conversions.
USTRUCT(meta = (Hidden))
struct FUAFNumericConversionTestStruct
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Int = 0;

	UPROPERTY()
	int64 Int64 = 0;

	UPROPERTY()
	float Float = 0.f;

	UPROPERTY()
	double Double = 0.0;
};
