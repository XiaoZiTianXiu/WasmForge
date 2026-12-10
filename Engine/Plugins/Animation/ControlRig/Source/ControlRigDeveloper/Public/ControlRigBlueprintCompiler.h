// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigVMBlueprintCompiler.h"

#define UE_API CONTROLRIGDEVELOPER_API

class FControlRigBlueprintCompiler : public FRigVMBlueprintCompiler
{
public:
	/** IBlueprintCompiler interface */
	UE_API virtual bool CanCompile(const UBlueprint* Blueprint) override;
	UE_API virtual void Compile(UBlueprint* Blueprint, const FKismetCompilerOptions& CompileOptions, FCompilerResultsLog& Results) override;
};

class FControlRigBlueprintCompilerContext : public FRigVMBlueprintCompilerContext
{
public:
	FControlRigBlueprintCompilerContext(UBlueprint* SourceSketch, FCompilerResultsLog& InMessageLog, const FKismetCompilerOptions& InCompilerOptions)
		: FRigVMBlueprintCompilerContext(SourceSketch, InMessageLog, InCompilerOptions)
	{
	}

	// FKismetCompilerContext interface
	UE_API virtual void SpawnNewClass(const FString& NewClassName) override;
	UE_API virtual void CopyTermDefaultsToDefaultObject(UObject* DefaultObject) override;
};

#undef UE_API
