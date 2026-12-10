// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Misc/AssertionMacros.h"
#include "Misc/Optional.h"
#include "RigVMPythonUtils.h"
#include "Templates/Casts.h"
#include "Templates/Function.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"

/**
 * Returns the Python name of the UFunction FunctionName on Class, such as add_link.
 * Fails to compile when ClassName has no member named FunctionName. An overloaded FunctionName compiles, which GET_FUNCTION_NAME_CHECKED refuses.
 * Returns an empty name, and ensures, when Class neither derives from nor implements ClassName.
 */
#define UE_GET_RIGVM_PYTHON_FUNCTION_NAME_CHECKED_FROM_CLASS(Class, ClassName, FunctionName) \
	RigVMPythonUtils::Private::FunctionToPythonName<ClassName>( \
		Class, \
		[]() \
		{ \
			struct FFunctionNameCheck : ClassName \
			{ \
				FFunctionNameCheck() = delete; \
				using ClassName::FunctionName; \
			}; \
			return FName(#FunctionName); \
		}())

/** Returns the Python name of the UFunction FunctionName on ClassName, such as add_link. Fails to compile when ClassName has no member named FunctionName. */
#define UE_GET_RIGVM_PYTHON_FUNCTION_NAME_CHECKED(ClassName, FunctionName) \
	UE_GET_RIGVM_PYTHON_FUNCTION_NAME_CHECKED_FROM_CLASS(ClassName::StaticClass(), ClassName, FunctionName)

namespace RigVMPythonUtils
{
	/** Names of the Python variables that GeneratePythonContextCommands defines and the generated commands use. */
	namespace ScriptVariableNames
	{
		inline constexpr TCHAR Asset[] = TEXT("asset");
		inline constexpr TCHAR RuntimeAsset[] = TEXT("runtime_asset");
		inline constexpr TCHAR Factory[] = TEXT("factory");
		inline constexpr TCHAR Library[] = TEXT("library");
		inline constexpr TCHAR LibraryController[] = TEXT("library_controller");
		inline constexpr TCHAR GraphController[] = TEXT("controller");
	}

	/** Returns the Python expression that names InClass, such as unreal.RigVMController. Returns an empty name without Python. */
	RIGVMDEVELOPER_API FString ClassToPythonName(const UClass* InClass);

	/** Returns the Python name of the UFunction InFunctionName on InClass, such as add_link. Returns an empty name when InClass has no such UFunction, or without Python. */
	RIGVMDEVELOPER_API FString FunctionToPythonName(const UClass* InClass, const FName& InFunctionName);

	/**
	 * Returns InValue as one Python constructor call of InStruct, such as unreal.RigElementKey(type=unreal.RigElementType.BONE, name="root"). Returns an empty string without Python.
	 *
	 * Lists each exported field that differs from the default, except Transient and deprecated fields.
	 * Leaves out a field it can't write. Ensures on that field unless it holds an enum value that isn't an entry of its enum.
	 */
	RIGVMDEVELOPER_API FString StructValueToPythonString(
		const UScriptStruct* InStruct,
		const void* InValue);

	/**
	 * Returns InValue as one Python constructor call of InStruct. Returns an empty string without Python, unless InStructWriter writes InValue.
	 *
	 * Lists each exported field that differs from the default, except Transient and deprecated fields.
	 * Leaves out a field it can't write. Ensures on that field unless it holds an enum value that isn't an entry of its enum.
	 * Calls InStructWriter first on every struct value, nested ones included, and uses its result when set.
	 */
	RIGVMDEVELOPER_API FString StructValueToPythonString(
		const UScriptStruct* InStruct,
		const void* InValue,
		TFunctionRef<TOptional<FString>(const UScriptStruct*, const void*)> InStructWriter);

	/** Returns InValue of InProperty as a Python literal. Returns an empty string for a type it can't write, and ensures. */
	RIGVMDEVELOPER_API FString PropertyValueToPythonString(
		const FProperty* InProperty,
		const void* InValue);

	/**
	 * Returns InValue of InProperty as a Python literal. Returns an empty string for a type it can't write, and ensures.
	 * Calls InStructWriter first on every struct value, nested ones included, and uses its result when set.
	 */
	RIGVMDEVELOPER_API FString PropertyValueToPythonString(
		const FProperty* InProperty,
		const void* InValue,
		TFunctionRef<TOptional<FString>(const UScriptStruct*, const void*)> InStructWriter);

	namespace Private
	{
		/**
		 * Returns the Python name of the UFunction InFunctionName on InClass, such as add_link.
		 * Returns an empty name, and ensures, when InClass neither derives from nor implements ClassType.
		 * Returns an empty name when InClass has no such UFunction, or without Python.
		 */
		template<typename ClassType>
		FString FunctionToPythonName(const UClass* InClass, const FName& InFunctionName)
		{
			bool bDerivesFromOrImplements = false;
			if constexpr (TIsIInterface<ClassType>::Value)
			{
				bDerivesFromOrImplements = InClass->ImplementsInterface(ClassType::UClassType::StaticClass());
			}
			else
			{
				bDerivesFromOrImplements = InClass->IsChildOf(ClassType::StaticClass());
			}

			if (!ensureMsgf(bDerivesFromOrImplements, TEXT("%s neither derives from nor implements %s"), *InClass->GetName(), *GetTypeName<ClassType>()))
			{
				return FString();
			}

			return RigVMPythonUtils::FunctionToPythonName(InClass, InFunctionName);
		}
	}
}
