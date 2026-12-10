// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IAnimBlueprintCompilerCreationContext.h"
#include "Templates/SubclassOf.h"

class FAnimBlueprintCompilerContext;

class FAnimBlueprintCompilerCreationContext : public IAnimBlueprintCompilerCreationContext
{
private:
	friend class FAnimBlueprintCompilerContext;
	
	FAnimBlueprintCompilerCreationContext(FAnimBlueprintCompilerContext* InCompilerContext)
		: CompilerContext(InCompilerContext)
	{}

	// IAnimBlueprintCompilerCreationContext interface
	virtual void RegisterKnownGraphSchema(TSubclassOf<UEdGraphSchema> InGraphSchemaClass) override;

private:
	FAnimBlueprintCompilerContext* CompilerContext;
};