// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StructUtils/InstancedStruct.h"
#include "WorkspaceState.generated.h"

class UWorkspace;
struct FWorkspaceDocumentState;

namespace UE::Workspace
{
	class FWorkspaceEditor;
	class FWorkspaceEditorModule;
}

UCLASS()
class UWorkspaceState : public UObject
{
	GENERATED_BODY()

	UWorkspaceState();

	// The object this state belongs to: the root asset when the workspace cannot be saved as an asset, otherwise the workspace
	static const UObject* GetWorkspaceStateSubject(const UWorkspace* InWorkspace);

	// Identifier the state is persisted under, stable across sessions even for a workspace that cannot be saved as an asset
	static FGuid GetWorkspaceStateGuid(const UWorkspace* InWorkspace);

	// Generate a file path used to persist workspace state
	static FString GetWorkspacePath(const UWorkspace* InWorkspace);

	// Save this workspace state to JSON
	void SaveToJson(const UWorkspace* InWorkspace);

	// Load this workspace state from JSON
	void LoadFromJson(const UWorkspace* InWorkspace);

	// Update soft object paths to any assets we reference
	void HandleAssetRenamed(const FAssetData& InAssetData, const FString& InOldName);

	// Accessors for user state
	void SetUserState(FInstancedStruct&& InUserState) { UserState = MoveTemp(InUserState); }
	const FInstancedStruct& GetUserState() const { return UserState; }

	// Path to the asset this state belongs to, to allow files to be more easily parsed out
	UPROPERTY()
	FSoftObjectPath WorkspacePath;

	// User workspace state
	UPROPERTY()
	FInstancedStruct UserState;

	// All the workspace documents we are persisting
	UPROPERTY()
	TArray<TInstancedStruct<FWorkspaceDocumentState>> DocumentStates;

	friend class UE::Workspace::FWorkspaceEditor;
	friend class UE::Workspace::FWorkspaceEditorModule;
	friend class UWorkspace;
};