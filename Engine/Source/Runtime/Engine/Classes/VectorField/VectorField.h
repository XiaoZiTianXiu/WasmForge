// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	VectorField: A 3D grid of vectors.
=============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Object.h"
#include "VectorField.generated.h"

UCLASS(MinimalAPI)
class UVectorField : public UObject
{
	GENERATED_UCLASS_BODY()

	/** Bounds of the volume in local space. */
	UPROPERTY(EditAnywhere, Category=VectorFieldBounds)
	FBox Bounds;

	/** The intensity with which to multiplie vectors in this field. */
	UPROPERTY(EditAnywhere, Category=VectorField)
	float Intensity;


	/**
	 * Initializes an instance for use with this vector field.
	 */
	virtual void InitInstance(class FVectorFieldInstance* Instance, bool bPreviewInstance);
};



