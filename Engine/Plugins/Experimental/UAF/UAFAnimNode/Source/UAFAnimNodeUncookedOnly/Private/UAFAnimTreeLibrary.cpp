// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFAnimTreeLibrary.h"

#include "AnimNextRigVMAssetEditorData.h"
#include "AnimNode/UAFAnimTree_EditorData.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "Factories/Factory.h"
#include "UncookedOnlyUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAnimTreeLibrary)

UUAFAnimTreeController* UUAFAnimTreeLibrary::GetAnimTreeController(UE::UAF::UUAFAnimTree* InAnimTree)
{
	if (InAnimTree == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("GetAnimTreeController: no anim tree given."));
		return nullptr;
	}

	UUAFAnimTree_EditorData* EditorData = Cast<UUAFAnimTree_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(InAnimTree));
	if (EditorData == nullptr)
	{
		UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("GetAnimTreeController: '%s' has no editor data."), *InAnimTree->GetPathName()));
		return nullptr;
	}

	return EditorData->GetOrCreateAnimTreeController();
}

UE::UAF::UUAFAnimTree* UUAFAnimTreeLibrary::CreateAnimTreeAsset(const FString& InPackagePath, const FString& InAssetName)
{
	// The factory lives in the editor module, which this one does not link
	UClass* FactoryClass = FindObject<UClass>(nullptr, TEXT("/Script/UAFAnimNodeEditor.UAFAnimTreeAssetFactory"));
	if (FactoryClass == nullptr || !FactoryClass->IsChildOf(UFactory::StaticClass()))
	{
		UUAFRigVMAssetEditorData::ReportError(TEXT("CreateAnimTreeAsset: the anim tree factory is not loaded."));
		return nullptr;
	}

	return Cast<UE::UAF::UUAFAnimTree>(UUAFRigVMAssetLibrary::CreateAsset(FactoryClass, FName(*InAssetName), InPackagePath));
}
