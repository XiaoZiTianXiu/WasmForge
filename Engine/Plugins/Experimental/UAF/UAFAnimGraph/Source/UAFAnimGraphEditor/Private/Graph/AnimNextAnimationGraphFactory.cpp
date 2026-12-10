// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/AnimNextAnimationGraphFactory.h"

#include "UAFCompilationScope.h"
#include "Graph/AnimNextAnimationGraph.h"
#include "Graph/AnimNextAnimationGraph_EditorData.h"
#include "UncookedOnlyUtils.h"
#include "Entries/AnimNextAnimationGraphEntry.h"
#include "Graph/RigUnit_AnimNextGraphRoot.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextAnimationGraphFactory)

UUAFAnimGraphFactory::UUAFAnimGraphFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UUAFAnimGraph::StaticClass();
}

bool UUAFAnimGraphFactory::ConfigureProperties()
{
	return true;
}

bool UUAFAnimGraphFactory::ShouldShowInNewMenu() const
{
	// Hides the Content Browser entry.
	// GetSupportedWorkflows blocks AssetTools creation, and FactoryCreateNew blocks callers that use the factory directly.
	return !UE::UAF::UncookedOnly::CVarHideTraitNodes.GetValueOnGameThread() && Super::ShouldShowInNewMenu();
}

EFactoryCreateWorkflow UUAFAnimGraphFactory::GetSupportedWorkflows() const
{
	// This is the gate for every AssetTools creation path, including create_asset from scripting.
	// AssetTools checks the workflows before anything else, so an empty set refuses before it touches any asset.
	// That also covers an overwrite, where AssetTools removes the existing graph before it calls FactoryCreateNew.
	// AssetTools then shows a generic unsupported-class message, so the warning names the CVar.
	// EFactoryCreateWorkflow has no named empty value.
	if (UE::UAF::UncookedOnly::CVarHideTraitNodes.GetValueOnGameThread())
	{
		UE_LOGF(LogAnimation, Warning, "Creating UAF Animation Graphs is disabled (a.UAF.AnimGraph.HideTraitNodes). Use the UAF node API instead.");
		return EFactoryCreateWorkflow{};
	}

	return Super::GetSupportedWorkflows();
}

UObject* UUAFAnimGraphFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn, FName CallingContext)
{
	// Callers that skip AssetTools, such as tests and tools that use the factory directly, reach this check.
	if (UE::UAF::UncookedOnly::CVarHideTraitNodes.GetValueOnGameThread())
	{
		UE_LOGF(LogAnimation, Warning,
			"Creating UAF Animation Graphs is disabled (a.UAF.AnimGraph.HideTraitNodes). Use the UAF node API instead. Asset '%ls' was not created.",
			*Name.ToString());
		return nullptr;
	}

	EObjectFlags FlagsToUse = Flags | RF_Public | RF_Standalone | RF_Transactional | RF_LoadCompleted;
	if(InParent == GetTransientPackage())
	{
		FlagsToUse &= ~RF_Standalone;
	}

	UUAFAnimGraph* NewAnimationGraph = NewObject<UUAFAnimGraph>(InParent, Class, Name, FlagsToUse);

	// Create internal editor data
	UUAFAnimGraph_EditorData* EditorData = NewObject<UUAFAnimGraph_EditorData>(NewAnimationGraph, TEXT("EditorData"), RF_Transactional);
	NewAnimationGraph->EditorData = EditorData;
	EditorData->Initialize(/*bRecompileVM*/false);

	// Add a single internal graph entry
	UAnimNextAnimationGraphEntry* NewGraph = EditorData->AddAnimationGraph(FRigUnit_AnimNextGraphRoot::DefaultEntryPoint, false, false);

	// Hide in the outliner - the asset itself represents the graph to users
	NewGraph->SetHiddenInOutliner(true);

	// Compile the initial skeleton
	UE::UAF::UncookedOnly::Compilation::RequestAssetCompilation(NewAnimationGraph);

	check(!EditorData->bErrorsDuringCompilation);

	return NewAnimationGraph;
}
