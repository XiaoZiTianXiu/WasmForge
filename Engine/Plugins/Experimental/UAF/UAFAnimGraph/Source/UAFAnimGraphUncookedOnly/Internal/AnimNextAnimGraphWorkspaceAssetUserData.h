// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextAssetWorkspaceAssetUserData.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Graph/AnimNextAnimationGraph.h"

#include "AnimNextAnimGraphWorkspaceAssetUserData.generated.h"

#define UE_API UAFANIMGRAPHUNCOOKEDONLY_API

USTRUCT()
struct FAnimNextAnimationGraphOutlinerData : public FAnimNextRigVMAssetOutlinerData
{
	GENERATED_BODY()

	FAnimNextAnimationGraphOutlinerData() = default;

	UUAFAnimGraph* GetAnimationGraph() const
	{
		return Cast<UUAFAnimGraph>(GetAsset());
	}
};

UCLASS(MinimalAPI)
class UAnimNextAnimGraphWorkspaceAssetUserData : public UAssetUserData
{
	GENERATED_BODY()

public:

	virtual bool IsEditorOnly() const override { return true; }

protected:

	UE_API virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;

	/** Get root asset workspace exports. */
	UE_API virtual void GetRootAssetExport(FAssetRegistryTagsContext Context) const;

	/** Get all workspace asset exports except for the root asset. */
	UE_API virtual void GetWorkspaceAssetExports(FAssetRegistryTagsContext Context) const;

protected:

	mutable FWorkspaceOutlinerItemExports CachedExports;
};

#undef UE_API