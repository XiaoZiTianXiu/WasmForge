// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "UObject/NameTypes.h"

#define UE_API METASOUNDEDITOR_API

struct FMetasoundFrontendLiteral;

// Literal values as scripts and agents read and write them. A formatted value parses back unchanged.
namespace Metasound::Editor
{
	/**
	 * A literal's value as a string a caller can write back. Scalars bare ("true", "440", "0.5", the
	 * string, an object's asset path), arrays as JSON. Floats at the shortest round-tripping precision.
	 *
	 * Empty for no value, a null object, or a value unreadable as its own type.
	 */
	UE_API FString FormatLiteralValue(const FMetasoundFrontendLiteral& Literal);

	/**
	 * A literal from a written value, read as DataType: "1" is an Int on an Int32 pin, a Float on a
	 * Float pin. Empty yields an empty literal, clearing the default. False with OutError when the
	 * value cannot be read as that type.
	 */
	UE_API bool TryParseLiteralValue(const FString& Value, FName DataType, FMetasoundFrontendLiteral& OutLiteral,
		FString& OutError);
}

#undef UE_API
