// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"

#include "RigHierarchyImportSettings.generated.h"

class USkeletalMesh;
template<typename T> struct TObjectPtr;

USTRUCT()
struct FRigHierarchyImportSettings
{
	GENERATED_BODY()

	FRigHierarchyImportSettings()
		: Mesh(nullptr)
	{
	}

	UPROPERTY(EditAnywhere, Category = "Hierarchy Import")
	TObjectPtr<USkeletalMesh> Mesh;
};

/**
 * Backing object for the modeless "Import Hierarchy" dialog.
 *
 * The dialog outlives the widget that opened it, so the settings cannot live on the widget: they must be owned by
 * the dialog and reference-collected, otherwise Mesh dangles once the widget is destroyed or the mesh is deleted.
 */
UCLASS()
class URigHierarchyImportSettingsObject : public UObject
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, Category = "Hierarchy Import", meta = (ShowOnlyInnerProperties))
	FRigHierarchyImportSettings Settings;
};
