// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/RenderGridBlueprintCompiler.h"

#include "RenderGrid/RenderGrid.h"
#include "Stats/StatsHierarchical.h"

#define LOCTEXT_NAMESPACE "RenderGridBlueprintCompiler"


bool UE::RenderGrid::FRenderGridBlueprintCompiler::CanCompile(const UBlueprint* Blueprint)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_FUNC()

	return (Blueprint && Blueprint->ParentClass && Blueprint->ParentClass->IsChildOf(URenderGrid::StaticClass()));
}

void UE::RenderGrid::FRenderGridBlueprintCompiler::Compile(UBlueprint* Blueprint, const FKismetCompilerOptions& CompileOptions, FCompilerResultsLog& Results)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_FUNC()

	FRenderGridBlueprintCompilerContext Compiler(Blueprint, Results, CompileOptions);
	Compiler.Compile();
}


#undef LOCTEXT_NAMESPACE
