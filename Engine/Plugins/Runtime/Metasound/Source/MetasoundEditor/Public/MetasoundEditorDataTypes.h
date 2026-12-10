// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "MetasoundFrontendLiteral.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

#include "MetasoundEditorDataTypes.generated.h"

/** One value of a MetaSound enum type. */
USTRUCT(MinimalAPI, meta = (PythonType))
struct FMetaSoundEnumEntry
{
	GENERATED_BODY()

	/** The qualified name, such as "ELfoWaveshapeType::Square". */
	UPROPERTY(meta = (PythonReadOnly))
	FName Name;

	UPROPERTY(meta = (PythonReadOnly))
	FString DisplayName;

	UPROPERTY(meta = (PythonReadOnly))
	FString Description;

	UPROPERTY(meta = (PythonReadOnly))
	int32 Value = 0;
};

/** A registered MetaSound data type. */
USTRUCT(MinimalAPI, meta = (PythonType))
struct FMetaSoundDataTypeInfo
{
	GENERATED_BODY()

	/** The name data type arguments take, such as "Float", "WaveAsset:Array" or "Enum:LfoWaveshapeType". */
	UPROPERTY(meta = (PythonReadOnly))
	FName DataTypeName;

	/** The kind of value a default holds. None means the type takes no default. */
	UPROPERTY(meta = (PythonReadOnly))
	EMetasoundFrontendLiteralType PreferredLiteralType = EMetasoundFrontendLiteralType::None;

	/** True for enum types. EnumEntries lists their values. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsEnum = false;

	/** True for array types, such as "Float:Array". */
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsArrayType = false;

	/**
	 * True when a graph input, output or variable can use an array of this type. The array type is DataTypeName
	 * followed by ":Array".
	 */
	UPROPERTY(meta = (PythonReadOnly))
	bool bHasArrayType = false;

	/** True when a graph input or output of this type can be a constructor pin. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsConstructorType = false;

	/** The enum's values, in declaration order. Empty for other types. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FMetaSoundEnumEntry> EnumEntries;
};
