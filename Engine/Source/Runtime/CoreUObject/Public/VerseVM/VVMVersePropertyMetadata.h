// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "VerseVM/VVMVerseAccessSpecifier.h"
#include "VerseVM/VVMVerseConstraints.h"

#include "VVMVersePropertyMetadata.generated.h"

// Stores per-property metadata for a Verse property on UVerseClass/UVerseStruct.
USTRUCT()
struct FVersePropertyMetadata
{
	GENERATED_BODY()

	UPROPERTY()
	FVerseIntConstraints IntConstraints;

	UPROPERTY()
	FVerseDoubleConstraints DoubleConstraints;

	// Verse access specifier declared on the field that owns this property.
	UPROPERTY()
	FVerseAccessSpecifier AccessSpecifier;

	// Only populated in BPVM
	UPROPERTY()
	FString AIDescription;
};
