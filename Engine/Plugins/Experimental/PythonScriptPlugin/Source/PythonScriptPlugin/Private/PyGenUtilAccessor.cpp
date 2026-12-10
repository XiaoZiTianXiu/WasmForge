// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "PyGenUtilAccessor.h"


#include "PyGenUtil.h"


#if WITH_PYTHON


void PyGenUtilAccessor::ExtractFunctionParamsAsProperties(const UFunction* InFunc, TArray<const FProperty*>& OutInputParams, TArray<const FProperty*>& OutOutputParams)
{
	OutInputParams.Empty();
	OutOutputParams.Empty();

	TArray<PyGenUtil::FGeneratedWrappedMethodParameter> InputParams;
	TArray<PyGenUtil::FGeneratedWrappedMethodParameter> OutputParams;
	PyGenUtil::ExtractFunctionParams(InFunc, InputParams, OutputParams);

	for (const PyGenUtil::FGeneratedWrappedMethodParameter& InputParam : InputParams)
	{
		OutInputParams.Add(InputParam.ParamProp);
	}
	for (const PyGenUtil::FGeneratedWrappedMethodParameter& OutputParam : OutputParams)
	{
		OutOutputParams.Add(OutputParam.ParamProp);
	}
}


FString PyGenUtilAccessor::GetModulePythonName(const FName InModuleName, const bool bIncludePrefix)
{
	return PyGenUtil::GetModulePythonName(InModuleName, bIncludePrefix);
}


FString PyGenUtilAccessor::GetClassPythonName(const UClass* InClass)
{
	return PyGenUtil::GetClassPythonName(InClass);	
}


TArray<TTuple<FSoftObjectPath, FString>> PyGenUtilAccessor::GetDeprecatedClassPythonNames(const UClass* InClass)
{
	return PyGenUtil::GetDeprecatedClassPythonNames(InClass);
}


FString PyGenUtilAccessor::GetStructPythonName(const UScriptStruct* InStruct)
{
	return PyGenUtil::GetStructPythonName(InStruct);
}


TArray<TTuple<FSoftObjectPath, FString>> PyGenUtilAccessor::GetDeprecatedStructPythonNames(const UScriptStruct* InStruct)
{
	return PyGenUtil::GetDeprecatedStructPythonNames(InStruct);
}


FString PyGenUtilAccessor::GetEnumPythonName(const UEnum* InEnum)
{
	return PyGenUtil::GetEnumPythonName(InEnum);
}


TArray<TTuple<FSoftObjectPath, FString>> PyGenUtilAccessor::GetDeprecatedEnumPythonNames(const UEnum* InEnum)
{
	return PyGenUtil::GetDeprecatedEnumPythonNames(InEnum);
}


FString PyGenUtilAccessor::GetEnumEntryPythonName(const UEnum* InEnum, const int32 InEntryIndex)
{
	return PyGenUtil::GetEnumEntryPythonName(InEnum, InEntryIndex);
}


TArray<FString> PyGenUtilAccessor::GetDeprecatedEnumEntryPythonNames(const UEnum* InEnum, const int32 InEntryIndex)
{
	return PyGenUtil::GetDeprecatedEnumEntryPythonNames(InEnum, InEntryIndex);
}


FString PyGenUtilAccessor::GetDelegatePythonName(const UFunction* InDelegateSignature)
{
	return PyGenUtil::GetDelegatePythonName(InDelegateSignature);
}


FString PyGenUtilAccessor::GetFunctionPythonName(const UFunction* InFunc)
{
	return PyGenUtil::GetFunctionPythonName(InFunc);	
}


TArray<TTuple<FSoftObjectPath, FString>> PyGenUtilAccessor::GetDeprecatedFunctionPythonNames(const UFunction* InFunc)
{
	return PyGenUtil::GetDeprecatedFunctionPythonNames(InFunc);
}


FString PyGenUtilAccessor::GetScriptMethodPythonName(const UFunction* InFunc)
{
	return PyGenUtil::GetScriptMethodPythonName(InFunc);
}


TArray<TTuple<FSoftObjectPath, FString>> PyGenUtilAccessor::GetDeprecatedScriptMethodPythonNames(const UFunction* InFunc)
{
	return PyGenUtil::GetDeprecatedScriptMethodPythonNames(InFunc);
}


FString PyGenUtilAccessor::GetScriptConstantPythonName(const UFunction* InFunc)
{
	return PyGenUtil::GetScriptConstantPythonName(InFunc);
}


TArray<TTuple<FSoftObjectPath, FString>> PyGenUtilAccessor::GetDeprecatedScriptConstantPythonNames(const UFunction* InFunc)
{
	return PyGenUtil::GetDeprecatedScriptConstantPythonNames(InFunc);
}


FString PyGenUtilAccessor::GetPropertyPythonName(const FProperty* InProp)
{
	return PyGenUtil::GetPropertyPythonName(InProp);
}


TArray<TTuple<FSoftObjectPath, FString>> PyGenUtilAccessor::GetDeprecatedPropertyPythonNames(const FProperty* InProp)
{
	return PyGenUtil::GetDeprecatedPropertyPythonNames(InProp);
}


FString PyGenUtilAccessor::GetParameterPythonName(const FProperty* InParam)
{
	return PyGenUtil::GetParameterPythonName(InParam);
}


FString PyGenUtilAccessor::GetPropertyPythonType(const FProperty* InProp)
{
	return PyGenUtil::GetPropertyPythonType(InProp);
}


bool PyGenUtilAccessor::ShouldExportClass(const UClass* InClass)
{
	return PyGenUtil::ShouldExportClass(InClass);
}


bool PyGenUtilAccessor::ShouldExportStruct(const UScriptStruct* InStruct)
{
	return PyGenUtil::ShouldExportStruct(InStruct);
}


bool PyGenUtilAccessor::ShouldExportEnum(const UEnum* InEnum)
{
	return PyGenUtil::ShouldExportEnum(InEnum);
}


bool PyGenUtilAccessor::ShouldExportEnumEntry(const UEnum* InEnum, const int32 InEntryIndex)
{
	return PyGenUtil::ShouldExportEnumEntry(InEnum, InEntryIndex);
}


bool PyGenUtilAccessor::ShouldExportFunction(const UFunction* InFunc)
{
	return PyGenUtil::ShouldExportFunction(InFunc);
}


bool PyGenUtilAccessor::ShouldExportProperty(const FProperty* InProp)
{
	return PyGenUtil::ShouldExportProperty(InProp);
}


bool PyGenUtilAccessor::ShouldExportEditorOnlyProperty(const FProperty* InProp)
{
	return PyGenUtil::ShouldExportEditorOnlyProperty(InProp);
}


#endif
