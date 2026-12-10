// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorkspaceSchema.h"
#include "DefaultWorkspaceSchema.generated.h"

// Workspace schema allowing all asset types
UCLASS()
class UDefaultWorkspaceSchema : public UWorkspaceSchema
{
	GENERATED_BODY()

	// UWorkspaceSchema interface
	virtual FText GetDisplayName() const { return FText::GetEmpty(); }
	virtual TConstArrayView<FTopLevelAssetPath> GetSupportedAssetClassPaths() const override { return TConstArrayView<FTopLevelAssetPath>(); }
	virtual bool SupportsMultipleAssets() const override { return true; }
	virtual bool CanSaveWorkspace() const override { return true; }
};