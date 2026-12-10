// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataflowRendering/DataflowRenderableTypeSettings.h"
#include "Math/Color.h"

#include "FleshVectorFieldRenderableType.generated.h"

UCLASS(MinimalAPI, AutoExpandCategories="")
class UDataflowFleshVectorFieldRenderSettings : public UDataflowRenderableTypeSettings
{
	GENERATED_BODY()
public:
	/** Controls the visibility of the vector field */
	UPROPERTY(EditAnywhere, Category = "VectorField")
	bool bVisible = false;

	/** Thickness of lines displaying the vector field */
	UPROPERTY(EditAnywhere, Category = "VectorField", meta = (EditCondition = "bVisible"))
	float LineThickness = 1.0f;

	/** Scalar to modify the length of the vectors in the vector field */
	UPROPERTY(EditAnywhere, Category = "VectorField", meta = (EditCondition = "bVisible"))
	float LengthScalar = 1.0f;
};

namespace UE::Flesh::Private
{
	void RegisterFleshVectorFieldRenderableTypes();
}
