// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigBlueprintEditorLibrary.h"

#include "ControlRigAssetActions.h"
#include "ControlRigEditorAsset.h"
#include "ControlRigRuntimeAsset.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Editor/Hierarchy/Views/SRigHierarchy.h"
#include "Editor/Hierarchy/Views/SModularRigHierarchy.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "RigVMModel/RigVMPin.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ControlRigBlueprintEditorLibrary)

FAutoConsoleCommand FCmdControlRigLoadAllAssets
(
	TEXT("ControlRig.LoadAllAssets"),
	TEXT("Loads all control rig assets."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		UControlRigBlueprintEditorLibrary::LoadAssetsByClass(UControlRigBlueprint::StaticClass());
	})
);

void UControlRigBlueprintEditorLibrary::CastToControlRigBlueprint(
	UObject* Object,
	ECastToControlRigBlueprintCases& Branches,
	UControlRigBlueprint*& AsControlRigBlueprint)
{
	AsControlRigBlueprint = Cast<UControlRigBlueprint>(Object);
	Branches = AsControlRigBlueprint == nullptr ? 
		ECastToControlRigBlueprintCases::CastFailed : 
		ECastToControlRigBlueprintCases::CastSucceeded;
}

namespace UE::ControlRigEditor::Private
{
	FControlRigAssetInterfacePtr FindControlRigEditorAsset(UObject* InRigAsset)
	{
		if (InRigAsset == nullptr)
		{
			return nullptr;
		}
		if (InRigAsset->Implements<UControlRigEditorAssetInterface>())
		{
			return InRigAsset;
		}
		// Loading a Blueprint Independent rig by path yields the runtime asset; its editor data lives in a separate editor asset.
		if (UControlRigRuntimeAsset* RuntimeAsset = Cast<UControlRigRuntimeAsset>(InRigAsset))
		{
			UObject* EditorAsset = RuntimeAsset->GetEditorAsset();
			if (EditorAsset && EditorAsset->Implements<UControlRigEditorAssetInterface>())
			{
				return EditorAsset;
			}
		}
		if (const UBlueprintGeneratedClass* GeneratedClass = Cast<UBlueprintGeneratedClass>(InRigAsset))
		{
			UObject* GeneratedBy = GeneratedClass->ClassGeneratedBy;
			if (GeneratedBy && GeneratedBy->Implements<UControlRigEditorAssetInterface>())
			{
				return GeneratedBy;
			}
		}
		return nullptr;
	}
}

void UControlRigBlueprintEditorLibrary::CastToControlRigAsset(
	UObject* Object,
	ECastToControlRigBlueprintCases& Branches,
	UObject*& AsControlRigAsset)
{
	AsControlRigAsset = UE::ControlRigEditor::Private::FindControlRigEditorAsset(Object).GetObject();
	Branches = AsControlRigAsset == nullptr ?
		ECastToControlRigBlueprintCases::CastFailed :
		ECastToControlRigBlueprintCases::CastSucceeded;
}

void UControlRigBlueprintEditorLibrary::SetPreviewMesh(UObject* InRigBlueprint, USkeletalMesh* PreviewMesh, bool bMarkAsDirty)
{
	if (FControlRigAssetInterfacePtr RigAsset = UE::ControlRigEditor::Private::FindControlRigEditorAsset(InRigBlueprint))
	{
		RigAsset->SetPreviewMesh(PreviewMesh, bMarkAsDirty);
	}
}

USkeletalMesh* UControlRigBlueprintEditorLibrary::GetPreviewMesh(UObject* InRigBlueprint)
{
	if (FControlRigAssetInterfacePtr RigAsset = UE::ControlRigEditor::Private::FindControlRigEditorAsset(InRigBlueprint))
	{
		return RigAsset->GetPreviewMesh();
	}
	return nullptr;
}

void UControlRigBlueprintEditorLibrary::RequestControlRigInit(UObject* InRigBlueprint)
{
	const FControlRigAssetInterfacePtr RigAsset = UE::ControlRigEditor::Private::FindControlRigEditorAsset(InRigBlueprint);
	if (UControlRigBlueprint* RigBlueprint = Cast<UControlRigBlueprint>(RigAsset.GetObject()))
	{
		RigBlueprint->RequestRigVMInit();
	}
	else if (UControlRigEditorAsset* EditorAsset = Cast<UControlRigEditorAsset>(RigAsset.GetObject()))
	{
		EditorAsset->RequestControlRigInit();
	}
}

TArray<UControlRigBlueprint*> UControlRigBlueprintEditorLibrary::GetCurrentlyOpenRigBlueprints()
{
	return UControlRigBlueprint::GetCurrentlyOpenRigBlueprints();
}

TArray<UObject*> UControlRigBlueprintEditorLibrary::GetCurrentlyOpenRigAssets()
{
	TArray<UObject*> Result;
	for (const FControlRigAssetInterfacePtr& RigAsset : IControlRigEditorAssetInterface::GetCurrentlyOpenRigAssets())
	{
		if (UObject* Object = RigAsset.GetObject())
		{
			Result.Add(Object);
		}
	}
	return Result;
}

TArray<UStruct*> UControlRigBlueprintEditorLibrary::GetAvailableRigUnits()
{
	UControlRigBlueprint* CDO = CastChecked<UControlRigBlueprint>(UControlRigBlueprint::StaticClass()->GetDefaultObject());
	return CDO->GetAvailableRigVMStructs();
}

URigHierarchy* UControlRigBlueprintEditorLibrary::GetHierarchy(UObject* InRigBlueprint)
{
	if (FControlRigAssetInterfacePtr RigAsset = UE::ControlRigEditor::Private::FindControlRigEditorAsset(InRigBlueprint))
	{
		return RigAsset->GetHierarchy();
	}
	return nullptr;
}

URigHierarchyController* UControlRigBlueprintEditorLibrary::GetHierarchyController(UObject* InRigBlueprint)
{
	if (FControlRigAssetInterfacePtr RigAsset = UE::ControlRigEditor::Private::FindControlRigEditorAsset(InRigBlueprint))
	{
		return RigAsset->GetHierarchyController();
	}
	return nullptr;
}

void UControlRigBlueprintEditorLibrary::SetupAllEditorMenus()
{
	SRigHierarchy::CreateContextMenu();
	SRigHierarchy::CreateDragDropMenu();
	SModularRigHierarchy::CreateContextMenu();
}

TArray<FRigModuleDescription> UControlRigBlueprintEditorLibrary::GetAvailableRigModules()
{
	TArray<FRigModuleDescription> ModuleDescriptions;
	
	// Load the asset registry module
	const FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));

	// Control Rig Blueprints and Blueprint Independent assets both tag their module settings as RigModuleSettings
	TArray<FAssetData> AssetDataList;
	AssetRegistryModule.Get().GetAssetsByClass(UControlRigBlueprint::StaticClass()->GetClassPathName(), AssetDataList, true);
	AssetRegistryModule.Get().GetAssetsByClass(UControlRigRuntimeAsset::StaticClass()->GetClassPathName(), AssetDataList, true);

	for(const FAssetData& AssetData : AssetDataList)
	{
		static const FName ModuleSettingsName = GET_MEMBER_NAME_CHECKED(UControlRigBlueprint, RigModuleSettings);
		if(AssetData.FindTag(ModuleSettingsName))
		{
			const FString TagValue = AssetData.GetTagValueRef<FString>(ModuleSettingsName);
			if(!TagValue.IsEmpty())
			{
				FRigModuleDescription ModuleDescription;
				ModuleDescription.Path = AssetData.ToSoftObjectPath();
				
				FRigVMPinDefaultValueImportErrorContext ErrorPipe;
				FRigModuleSettings::StaticStruct()->ImportText(*TagValue, &ModuleDescription.Settings, nullptr, PPF_None, &ErrorPipe, FString());
				if(ErrorPipe.NumErrors == 0)
				{
					if(ModuleDescription.Settings.IsValidModule())
					{
						ModuleDescriptions.Add(ModuleDescription);
					}
				}
			}
		}
	}
	
	return ModuleDescriptions;
}

UControlRigRuntimeAsset* UControlRigBlueprintEditorLibrary::CreateControlRigAssetFromBlueprint(UControlRigBlueprint* InRigBlueprint)
{
	return FControlRigAssetActions::CreateNewControlRigAsset(InRigBlueprint);
}
