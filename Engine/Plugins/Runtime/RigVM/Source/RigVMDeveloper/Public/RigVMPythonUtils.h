// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Math/Color.h"
#include "Math/Transform.h"
#include "Math/Vector2D.h"
#include "Misc/CoreMiscDefines.h"
#include "RigVMDeveloperModule.h"
#include "UObject/Class.h"
#include "UObject/ReflectedTypeAccessors.h"

class UEnum;

namespace RigVMPythonUtils
{
	/** How should PythonizeName adjust the final name? */
	enum UE_DEPRECATED(5.9, "PythonizeName doesn't always produce the name Python uses. A solution should follow the PythonScriptPlugin instead.") EPythonizeNameCase : uint8
	{
		/** lower_snake_case */
		Lower,
		/** UPPER_SNAKE_CASE */
		Upper,
	};
	
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	UE_DEPRECATED(5.9, "PythonizeName doesn't always produce the name Python uses. A solution should follow the PythonScriptPlugin instead.")
	RIGVMDEVELOPER_API FString PythonizeName(FStringView InName, const EPythonizeNameCase InNameCase = EPythonizeNameCase::Lower);
PRAGMA_ENABLE_DEPRECATION_WARNINGS

	RIGVMDEVELOPER_API FString TransformToPythonString(const FTransform& Transform);

	RIGVMDEVELOPER_API FString Vector2DToPythonString(const FVector2D& Vector);

	RIGVMDEVELOPER_API FString LinearColorToPythonString(const FLinearColor& Color);

	/** Returns InString as a double-quoted Python string literal, with backslash, newline, carriage return, tab and both quotes escaped. */
	RIGVMDEVELOPER_API FString StringToPythonString(const FString& InString);

	/** Returns InValue as a Python literal that reads back as the same float, or float('inf'), float('-inf') or float('nan') when InValue isn't finite. */
	RIGVMDEVELOPER_API FString FloatToPythonString(const float InValue);

	/** Returns InValue as a Python literal that reads back as the same double, or float('inf'), float('-inf') or float('nan') when InValue isn't finite. */
	RIGVMDEVELOPER_API FString FloatToPythonString(const double InValue);

	/**
	 * Returns the Python expression for the entry Value of Enum, such as unreal.RigElementType.BONE.
	 * Returns an empty string when Value isn't an entry of Enum, or without Python.
	 */
	RIGVMDEVELOPER_API FString EnumValueToPythonString(UEnum* Enum, int64 Value);
	
	template<typename T>
	FString EnumValueToPythonString(int64 Value)
	{
		return EnumValueToPythonString(StaticEnum<T>(), Value);
	}

	/** Returns the Python expression that names InStruct, such as unreal.RigElementKey. Returns an empty name without Python. */
	RIGVMDEVELOPER_API FString StructToPythonName(const UScriptStruct* InStruct);

	/** Returns the Python name of the property InPropertyName on InStruct, such as tool_tip. Returns an empty name when InStruct has no such property, or without Python. */
	RIGVMDEVELOPER_API FString PropertyToPythonName(const UStruct* InStruct, const FName& InPropertyName);
	
#if WITH_EDITOR
	RIGVMDEVELOPER_API void Print(const FString& BlueprintTitle, const FString& InMessage);

	UE_DEPRECATED(5.9, "Print each line of GeneratePythonContextCommands(AssetPath, false) on the URigVMEditorAsset or URigVMBlueprint with RigVMPythonUtils::Print instead.")
	RIGVMDEVELOPER_API void PrintPythonContext(const FString& InBlueprintName);

#endif
}
