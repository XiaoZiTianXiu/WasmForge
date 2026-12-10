// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimBlueprintCompilerCreationContext.h"
#include "AnimBlueprintCompiler.h"
#include "EdGraph/EdGraphSchema.h"

void FAnimBlueprintCompilerCreationContext::RegisterKnownGraphSchema(TSubclassOf<UEdGraphSchema> InGraphSchemaClass)
{
	CompilerContext->KnownGraphSchemas.AddUnique(InGraphSchemaClass);
}

