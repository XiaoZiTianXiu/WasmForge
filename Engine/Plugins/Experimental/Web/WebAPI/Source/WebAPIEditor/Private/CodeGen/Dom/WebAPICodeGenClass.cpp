// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CodeGen/Dom/WebAPICodeGenClass.h"

#include "CodeGen/Dom/WebAPICodeGenBase.h"
#include "CodeGen/Dom/WebAPICodeGenFunction.h"
#include "CodeGen/Dom/WebAPICodeGenStruct.h"

FWebAPICodeGenClass::FWebAPICodeGenClass(const FWebAPICodeGenStruct& InStruct)
	: Super::FWebAPICodeGenStruct(InStruct)
{
}

const TSharedPtr<FWebAPICodeGenFunction>& FWebAPICodeGenClass::FindOrAddFunction(const FWebAPINameVariant& InName)
{
	const TSharedPtr<FWebAPICodeGenFunction>* FoundFunction = Functions.FindByPredicate([&InName](const TSharedPtr<FWebAPICodeGenFunction>& InFunction)
	{
		return InFunction->Name == InName;
	});

	if(!FoundFunction)
	{
		const TSharedPtr<FWebAPICodeGenFunction>& Function = Functions.Emplace_GetRef(MakeShared<FWebAPICodeGenFunction>());
		Function->Name = InName;
		return Function;
	}

	return *FoundFunction;
}
