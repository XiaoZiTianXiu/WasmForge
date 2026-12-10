// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorkspaceState.h"

#include "JsonObjectConverter.h"
#include "Workspace.h"
#include "WorkspaceDocumentState.h"
#include "WorkspaceSchema.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "UObject/SoftObjectPath.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WorkspaceState)

UWorkspaceState::UWorkspaceState()
{
	if(!HasAnyFlags(RF_ClassDefaultObject))
	{
		IAssetRegistry& AssetRegistry = FModuleManager::Get().LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		AssetRegistry.OnAssetRenamed().AddUObject(this, &UWorkspaceState::HandleAssetRenamed);
	}
}

const UObject* UWorkspaceState::GetWorkspaceStateSubject(const UWorkspace* InWorkspace)
{
	// A workspace that cannot be saved as an asset is rebuilt every session, so its root asset is the only stable identity it has
	if (!InWorkspace->GetSchema()->CanSaveWorkspace())
	{
		if (const UObject* RootAsset = InWorkspace->GetRootAsset())
		{
			return RootAsset;
		}
	}

	return InWorkspace;
}

FGuid UWorkspaceState::GetWorkspaceStateGuid(const UWorkspace* InWorkspace)
{
	// The workspace's own Guid is only stable when the state belongs to the workspace itself
	const UObject* Subject = GetWorkspaceStateSubject(InWorkspace);
	if (Subject != InWorkspace)
	{
		return FGuid::NewDeterministicGuid(FSoftObjectPath(Subject).ToString());
	}

	return InWorkspace->Guid;
}

FString UWorkspaceState::GetWorkspacePath(const UWorkspace* InWorkspace)
{
	// Save the file to a specific directory, keyed by GUID
	TStringBuilder<512> PathBuilder;
	PathBuilder.Append(FPaths::ProjectSavedDir());
	PathBuilder.Append(TEXT("Config/Workspace/"));
	GetWorkspaceStateGuid(InWorkspace).AppendString(PathBuilder);
	PathBuilder.Append(TEXT(".json"));
	return PathBuilder.ToString();
}

void UWorkspaceState::SaveToJson(const UWorkspace* InWorkspace)
{
	// Record the path we saved this with
	WorkspacePath = FSoftObjectPath(GetWorkspaceStateSubject(InWorkspace));

	FString String;
	const FString FileName = GetWorkspacePath(InWorkspace);
	if(FJsonObjectConverter::UStructToJsonObjectString(StaticClass(), this, String))
	{
		FFileHelper::SaveStringToFile(String, *FileName);
	}
}

void UWorkspaceState::LoadFromJson(const UWorkspace* InWorkspace)
{
	FString String;
	const FString FileName = GetWorkspacePath(InWorkspace);
	if(FFileHelper::LoadFileToString(String, *FileName))
	{
		FJsonObjectConverter::JsonObjectStringToUStruct<UWorkspaceState>(String, this);
	}

	// Record the path we loaded this with
	WorkspacePath = FSoftObjectPath(GetWorkspaceStateSubject(InWorkspace));
}

void UWorkspaceState::HandleAssetRenamed(const FAssetData& InAssetData, const FString& InOldName)
{
	// Rewrites every soft path the state holds rather than only the documents', so paths inside schema-defined user
	// state follow a rename too, as do any fields added later
	FSoftObjectPathFixupArchive FixupArchive(InOldName, InAssetData.GetSoftObjectPath().ToString());
	FixupArchive.Fixup(this);
}
