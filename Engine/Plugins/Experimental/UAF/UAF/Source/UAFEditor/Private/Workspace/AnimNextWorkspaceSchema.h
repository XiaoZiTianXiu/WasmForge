// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorkspaceSchema.h"
#include "UAF/Viewport/ViewportSceneDescription.h"

#include "AnimNextWorkspaceSchema.generated.h"

// Workspace schema allowing all asset types
UCLASS()
class UAnimNextWorkspaceSchema : public UWorkspaceSchema
{
	GENERATED_BODY()

	// UWorkspaceSchema interface
	virtual FText GetDisplayName() const override;
	virtual TConstArrayView<FTopLevelAssetPath> GetSupportedAssetClassPaths() const override;
	virtual void OnSaveWorkspaceState(TSharedRef<UE::Workspace::IWorkspaceEditor> InWorkspaceEditor, FInstancedStruct& OutWorkspaceState) const override;
	virtual void OnLoadWorkspaceState(TSharedRef<UE::Workspace::IWorkspaceEditor> InWorkspaceEditor, const FInstancedStruct& InWorkspaceState) const override;
	virtual bool SupportsViewport() const { return true; };
	virtual TObjectPtr<UWorkspaceViewportSceneDescription> CreateSceneDescription() const { return NewObject<UUAFViewportSceneDescription>(); }
	virtual bool SupportsMultipleAssets() const { return false; }
	virtual bool HasPersistentRootAsset() const { return true; }
	virtual bool CanSaveWorkspace() const { return false; }
};