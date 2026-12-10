// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimBlueprintVariableCreationContext.h"
#include "AnimBlueprintCompiler.h"

FProperty* FAnimBlueprintVariableCreationContext::CreateVariable(const FName Name, const FEdGraphPinType& Type)
{
	return CompilerContext->CreateVariable(Name, Type);
}

FProperty* FAnimBlueprintVariableCreationContext::CreateUniqueVariable(UObject* InForObject, const FEdGraphPinType& Type)
{
	return CompilerContext->CreateUniqueVariable(InForObject, Type);
}
