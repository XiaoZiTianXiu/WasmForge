// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IClassVariableCreator.h"

class FAnimBlueprintCompilerContext;

class FAnimBlueprintVariableCreationContext : public IAnimBlueprintVariableCreationContext
{
private:
	friend class FAnimBlueprintCompilerContext;

	FAnimBlueprintVariableCreationContext(FAnimBlueprintCompilerContext* InCompilerContext)
		: CompilerContext(InCompilerContext)
	{}
	
	// IAnimBlueprintVariableCreationContext interface
	virtual FProperty* CreateVariable(const FName Name, const FEdGraphPinType& Type) override;
	virtual FProperty* CreateUniqueVariable(UObject* InForObject, const FEdGraphPinType& Type) override;

	FAnimBlueprintCompilerContext* CompilerContext;
};