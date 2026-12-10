// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Units/Execution/RigUnit_DynamicHierarchy.h"

#include "RigUnit_DirectMeshControl.generated.h"


/**
 * FRigUnit_SetupShapeLibraryFromLayer reads a polygroup triangle label layer from the source skeletal mesh, generates per-polygroup sub-meshes
 * and registers a UControlRigShapeLibrary out of it.
 */

USTRUCT(meta=(DisplayName="Set Shape Library from Layer", Keywords="Direct Mesh Control, Surface Selection", Varying))
struct FRigUnit_SetupShapeLibraryFromLayer : public FRigUnit_DynamicHierarchyBaseMutable
{
	GENERATED_BODY()

	FRigUnit_SetupShapeLibraryFromLayer()
	{
		LayerName = "dmc-polygroup";
	}

	RIGVM_METHOD()
	virtual void Execute() override;

	/* The layer to extract */
	UPROPERTY(meta = (Input))
	FName LayerName;
	
	/* Sub-component name to extract the data from */
	UPROPERTY(meta = (Input))
	FName SubComponent;
	
	/* The extracted groups */
	UPROPERTY(meta = (Output))
	TArray<FName> GroupNames;
};
