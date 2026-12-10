// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

#include "MetasoundEditorGraphTypes.generated.h"

/** A graph input, output or variable. */
USTRUCT(MinimalAPI, meta = (PythonType))
struct FMetaSoundGraphMember
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FName Name;

	UPROPERTY(meta = (PythonReadOnly))
	FName DataType;

	/** Read once at construction rather than every block. False for variables. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsConstructor = false;

	/**
	 * Interface the member comes from, which fixes its name and type. None for a member the author added, and
	 * for variables.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	FName InterfaceName;
};

/** A graph input's default value on one page. */
USTRUCT(MinimalAPI, meta = (PythonType))
struct FMetaSoundGraphInputPageDefault
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FName InputName;

	UPROPERTY(meta = (PythonReadOnly))
	FName DataType;

	/**
	 * Read as DataType. Scalars bare ("true", "440", "0.5", the string, an object's asset path), arrays as JSON.
	 * Empty when the default stores no value. UMetaSoundEditorSubsystem::SetGraphInputPageDefault takes the same text.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	FString Value;

	/** Page Value is stored on. When resolved, this can differ from the page asked for. */
	UPROPERTY(meta = (PythonReadOnly))
	FName PageName;
};
