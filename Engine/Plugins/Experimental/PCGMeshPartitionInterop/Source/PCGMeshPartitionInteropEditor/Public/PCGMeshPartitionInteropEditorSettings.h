// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "PCGMeshPartitionInteropEditorSettings.generated.h"

UCLASS(MinimalAPI, config=EditorPerProjectUserSettings, meta = (DisplayName = "PCG Mesh Partition Interop Editor Settings"))
class UPCGMeshPartitionInteropEditorSettings : public UObject
{
	GENERATED_BODY()

public:
	/** Color used for data pins of type Mesh Terrain Section */
	UPROPERTY(EditAnywhere, config, Category = Node, meta = (HideAlphaChannel))
	FLinearColor MeshTerrainSectionDataPinColor = FLinearColor(0.75f, 0.55f, 0.35f);
};
