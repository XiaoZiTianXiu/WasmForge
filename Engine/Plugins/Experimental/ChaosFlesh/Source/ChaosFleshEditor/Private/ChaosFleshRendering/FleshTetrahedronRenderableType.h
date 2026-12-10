// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataflowRendering/DataflowRenderableTypeSettings.h"
#include "Math/Color.h"

#include "FleshTetrahedronRenderableType.generated.h"

UCLASS(MinimalAPI, AutoExpandCategories="")
class UDataflowFleshTetrahedronRenderSettings : public UDataflowRenderableTypeSettings
{
	GENERATED_BODY()
public:
	/** Controls the visibility of the tetrahedrons */
	UPROPERTY(EditAnywhere, Category = "Tetrahedrons")
	bool bVisible = false;

	/** Thickness of lines displaying the tetrahedrons */
	UPROPERTY(EditAnywhere, Category = "Tetrahedrons", meta = (EditCondition = "bVisible"))
	float LineThickness = 1.0f;

	/** Color of lines displaying the tetrahedrons */
	UPROPERTY(EditAnywhere, Category = "Tetrahedrons", meta = (EditCondition = "bVisible"))
	FColor LineColor = FColor::Yellow;
};

namespace UE::Flesh::Private
{
	void RegisterFleshTetrahedronRenderableTypes();
}
