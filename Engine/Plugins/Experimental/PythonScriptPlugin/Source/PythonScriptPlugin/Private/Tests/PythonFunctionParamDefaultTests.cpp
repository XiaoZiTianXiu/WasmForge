// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_PYTHON && WITH_EDITOR

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "PyGenUtil.h"
#include "PyTest.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

BEGIN_DEFINE_SPEC(
	FPythonFunctionParamDefaultSpec,
	"Python.FunctionParamDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	const UFunction* Function = nullptr;
	TArray<PyGenUtil::FGeneratedWrappedMethodParameter> InputParams;
	const PyGenUtil::FGeneratedWrappedMethodParameter* FindInputParam(const FName InParamName) const
	{
		return InputParams.FindByPredicate([InParamName](const PyGenUtil::FGeneratedWrappedMethodParameter& InParam)
		{
			return InParam.ParamProp && InParam.ParamProp->GetFName() == InParamName;
		});
	}
END_DEFINE_SPEC(FPythonFunctionParamDefaultSpec)

void FPythonFunctionParamDefaultSpec::Define()
{
	BeforeEach([this]()
	{
		Function = UPyTestObject::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UPyTestObject, FuncTakingMetaDataNamedParams));
		InputParams.Reset();
		TArray<PyGenUtil::FGeneratedWrappedMethodParameter> OutputParams;
		if (TestNotNull(TEXT("Test function"), Function))
		{
			PyGenUtil::ExtractFunctionParams(Function, InputParams, OutputParams);
		}
	});

	It(TEXT("Does not use a function's documentation or display meta-data as the default of a parameter with the same name"), [this]()
	{
		for (const FName MetaDataKey : { FName("Comment"), FName("ToolTip"), FName("ShortToolTip"), FName("DisplayName"), FName("Category"), FName("Keywords"), FName("CompactNodeTitle") })
		{
			const FString KeyName = MetaDataKey.ToString();
			TestTrue(FString::Printf(TEXT("The function has %s meta-data"), *KeyName), Function->HasMetaData(MetaDataKey));
			const PyGenUtil::FGeneratedWrappedMethodParameter* Param = FindInputParam(MetaDataKey);
			if (TestNotNull(FString::Printf(TEXT("%s parameter"), *KeyName), Param))
			{
				TestFalse(FString::Printf(TEXT("%s is a required parameter"), *KeyName), Param->ParamDefaultValue.IsSet());
			}
		}
	});

	It(TEXT("Still uses a default set as meta-data under the parameter's own name"), [this]()
	{
		const PyGenUtil::FGeneratedWrappedMethodParameter* Param = FindInputParam("InValue");
		if (TestNotNull(TEXT("InValue parameter"), Param) && TestTrue(TEXT("InValue has a default"), Param->ParamDefaultValue.IsSet()))
		{
			TestEqual(TEXT("InValue default"), Param->ParamDefaultValue.GetValue(), FString(TEXT("7")));
		}
	});

	It(TEXT("Uses the default of a non-native function's parameter named after a documentation key, as Blueprint stores it there"), [this]()
	{
		// The Blueprint compiler writes an input's default under the input's name after the function's own meta-data,
		// so for a function on a non-native class the key holds the parameter's default.
		for (const bool bNativeOwner : { false, true })
		{
			const TStrongObjectPtr<UClass> OwnerClass(NewObject<UClass>(GetTransientPackage(), NAME_None, RF_Transient));
			if (bNativeOwner)
			{
				OwnerClass->ClassFlags |= CLASS_Native;
			}
			UFunction* OwnedFunction = NewObject<UFunction>(OwnerClass.Get(), TEXT("FuncTakingCategory"), RF_Transient);
			FStrProperty* CategoryParam = new FStrProperty(OwnedFunction, FName("Category"));
			CategoryParam->PropertyFlags |= CPF_Parm;
			OwnedFunction->AddCppProperty(CategoryParam);
			OwnedFunction->Bind();
			OwnedFunction->StaticLink(true);
			OwnedFunction->SetMetaData(TEXT("Category"), TEXT("Default Category"));

			TArray<PyGenUtil::FGeneratedWrappedMethodParameter> OwnedInputParams;
			TArray<PyGenUtil::FGeneratedWrappedMethodParameter> OwnedOutputParams;
			PyGenUtil::ExtractFunctionParams(OwnedFunction, OwnedInputParams, OwnedOutputParams);
			if (!TestEqual(TEXT("One input parameter"), OwnedInputParams.Num(), 1))
			{
				continue;
			}
			if (bNativeOwner)
			{
				TestFalse(TEXT("A native function's Category parameter has no default"), OwnedInputParams[0].ParamDefaultValue.IsSet());
			}
			else if (TestTrue(TEXT("A non-native function's Category parameter has a default"), OwnedInputParams[0].ParamDefaultValue.IsSet()))
			{
				TestEqual(TEXT("Category default"), OwnedInputParams[0].ParamDefaultValue.GetValue(), FString(TEXT("Default Category")));
			}
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_PYTHON && WITH_EDITOR
