// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimTreeAssetFactory.h"
#include "Editor.h"
#include "UAFCompilationScope.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "AnimNode/UAFAnimTree_EditorData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimTreeAssetFactory)

UUAFAnimTreeAssetFactory::UUAFAnimTreeAssetFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UE::UAF::UUAFAnimTree::StaticClass();
}

UObject* UUAFAnimTreeAssetFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn, FName CallingContext)
{
	UE::UAF::UUAFAnimTree* NewUAFAnimTree =  NewObject<UE::UAF::UUAFAnimTree>(InParent, Class, Name, Flags);
	
	// Create internal editor data
	UUAFAnimTree_EditorData* EditorData = NewObject<UUAFAnimTree_EditorData>(NewUAFAnimTree, TEXT("EditorData"), RF_Transactional);
	NewUAFAnimTree->SetEditorData(EditorData);

	// Without this the asset's RigVM client has no outer host until the asset is saved and reloaded, so the first
	// recompile from an authoring edit asserts.
	EditorData->Initialize(/*bRecompileVM*/false);

	UE::UAF::UncookedOnly::Compilation::RequestAssetCompilation(NewUAFAnimTree);
	ensure(!EditorData->bErrorsDuringCompilation);

	return NewUAFAnimTree;
}
