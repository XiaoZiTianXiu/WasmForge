// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorkspaceAssetRegistryInfo.h"
#include "WorkspaceDocumentState.generated.h"

// Base struct used to persist workspace document state
USTRUCT()
struct FWorkspaceDocumentState
{
	GENERATED_BODY()

	FWorkspaceDocumentState() = default;

	explicit FWorkspaceDocumentState(const UObject* InObject, const FWorkspaceOutlinerItemExport& InExport)
		: Object(InObject), Export(InExport)
	{}

	UPROPERTY()
	FSoftObjectPath Object;

	// Export provided when opening object
	UPROPERTY()
	FWorkspaceOutlinerItemExport Export;

	friend bool operator==(const FWorkspaceDocumentState& LHS, const FWorkspaceDocumentState& RHS)
	{
		return LHS.Object == RHS.Object && GetTypeHash(LHS.Export) == GetTypeHash(RHS.Export);
	}
};
