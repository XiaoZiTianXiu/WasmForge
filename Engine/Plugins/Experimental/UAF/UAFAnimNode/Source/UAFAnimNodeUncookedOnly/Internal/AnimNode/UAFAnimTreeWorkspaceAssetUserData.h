// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/AssetUserData.h"
#include "WorkspaceAssetRegistryInfo.h"

#include "UAFAnimTreeWorkspaceAssetUserData.generated.h"

#define UE_API UAFANIMNODEUNCOOKEDONLY_API

class UUAFAnimTree_EditorData;

/**
 * Publishes an anim tree's workspace outliner items to the asset registry.
 */
UCLASS(MinimalAPI)
class UUAFAnimTreeWorkspaceAssetUserData : public UAssetUserData
{
	GENERATED_BODY()

public:
	virtual bool IsEditorOnly() const override { return true; }

protected:
	UE_API virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;

private:
	/** Appends one item per asset the authoring graph references, parented to the tree's root item. */
	void AppendGraphAssetReferences(const UUAFAnimTree_EditorData& EditorData) const;

	mutable FWorkspaceOutlinerItemExports CachedExports;
};

#undef UE_API
