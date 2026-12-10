// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Templates/Tuple.h"

class FName;
class FProperty;
class UClass;
class UEnum;
class UFunction;
class UScriptStruct;
struct FSoftObjectPath;


#if WITH_PYTHON


//
// PyGenUtilAccessor
//
// Provides some internal access to functionality in PyGenUtil. Not available for non-Engine use. See corresponding functions in PyGenUtil.
//


namespace PyGenUtilAccessor
{
	PYTHONSCRIPTPLUGIN_API void ExtractFunctionParamsAsProperties(const UFunction* InFunc, TArray<const FProperty*>& OutInputParams, TArray<const FProperty*>& OutOutputParams);
	
	PYTHONSCRIPTPLUGIN_API FString GetModulePythonName(FName InModuleName, bool bIncludePrefix = true);
	PYTHONSCRIPTPLUGIN_API FString GetClassPythonName(const UClass* InClass);
	PYTHONSCRIPTPLUGIN_API TArray<TTuple<FSoftObjectPath, FString>> GetDeprecatedClassPythonNames(const UClass* InClass);
	PYTHONSCRIPTPLUGIN_API FString GetStructPythonName(const UScriptStruct* InStruct);
	PYTHONSCRIPTPLUGIN_API TArray<TTuple<FSoftObjectPath, FString>> GetDeprecatedStructPythonNames(const UScriptStruct* InStruct);
	PYTHONSCRIPTPLUGIN_API FString GetEnumPythonName(const UEnum* InEnum);
	PYTHONSCRIPTPLUGIN_API TArray<TTuple<FSoftObjectPath, FString>> GetDeprecatedEnumPythonNames(const UEnum* InEnum);
	PYTHONSCRIPTPLUGIN_API FString GetEnumEntryPythonName(const UEnum* InEnum, int32 InEntryIndex);
	PYTHONSCRIPTPLUGIN_API TArray<FString> GetDeprecatedEnumEntryPythonNames(const UEnum* InEnum, int32 InEntryIndex);
	PYTHONSCRIPTPLUGIN_API FString GetDelegatePythonName(const UFunction* InDelegateSignature);
	PYTHONSCRIPTPLUGIN_API FString GetFunctionPythonName(const UFunction* InFunc);
	PYTHONSCRIPTPLUGIN_API TArray<TTuple<FSoftObjectPath, FString>> GetDeprecatedFunctionPythonNames(const UFunction* InFunc);
	PYTHONSCRIPTPLUGIN_API FString GetScriptMethodPythonName(const UFunction* InFunc);
	PYTHONSCRIPTPLUGIN_API TArray<TTuple<FSoftObjectPath, FString>> GetDeprecatedScriptMethodPythonNames(const UFunction* InFunc);
	PYTHONSCRIPTPLUGIN_API FString GetScriptConstantPythonName(const UFunction* InFunc);
	PYTHONSCRIPTPLUGIN_API TArray<TTuple<FSoftObjectPath, FString>> GetDeprecatedScriptConstantPythonNames(const UFunction* InFunc);
	PYTHONSCRIPTPLUGIN_API FString GetPropertyPythonName(const FProperty* InProp);
	PYTHONSCRIPTPLUGIN_API TArray<TTuple<FSoftObjectPath, FString>> GetDeprecatedPropertyPythonNames(const FProperty* InProp);
	PYTHONSCRIPTPLUGIN_API FString GetParameterPythonName(const FProperty* InParam);
	PYTHONSCRIPTPLUGIN_API FString GetPropertyPythonType(const FProperty* InProp);
	
	PYTHONSCRIPTPLUGIN_API bool ShouldExportClass(const UClass* InClass);
	PYTHONSCRIPTPLUGIN_API bool ShouldExportStruct(const UScriptStruct* InStruct);
	PYTHONSCRIPTPLUGIN_API bool ShouldExportEnum(const UEnum* InEnum);
	PYTHONSCRIPTPLUGIN_API bool ShouldExportEnumEntry(const UEnum* InEnum, int32 InEntryIndex);
	PYTHONSCRIPTPLUGIN_API bool ShouldExportFunction(const UFunction* InFunc);
	PYTHONSCRIPTPLUGIN_API bool ShouldExportProperty(const FProperty* InProp);
	PYTHONSCRIPTPLUGIN_API bool ShouldExportEditorOnlyProperty(const FProperty* InProp);
};


#endif	// WITH_PYTHON
