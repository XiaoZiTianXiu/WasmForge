// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataflowRendering/DataflowRenderableTypeSettings.h"
#include "DataflowRendering/DataflowRenderableTypeUtils.h"

#include "DataflowVolumeRenderableType.generated.h"

UCLASS(MinimalAPI, AutoExpandCategories = "Surface|ConstantColor, Surface|RandomColor, Surface|ColorBySize")
class UDataflowVolumeRenderSettings : public UDataflowRenderableTypeSettings
{
	GENERATED_BODY()

public:
	UDataflowVolumeRenderSettings();

	UPROPERTY(EditAnywhere, Category = "Volume", meta = (ShowOnlyInnerProperties))
	FDataflowColorCommonRenderSettings ColorSettings;

	/** Voxels to display the volume gets generated at the Isovalue */
	UPROPERTY(EditAnywhere, Category = "Volume", meta = (UIMin = -3, UIMax = 3))
	float IsoValue = 0.f;

	/** Scale applied to display the voxels */
	UPROPERTY(EditAnywhere, Category = "Volume", meta = (UIMin = 0.001f, ClampMin = 0.001f, UIMax = 1.f, ClampMax = 1.f))
	float VoxelScale = .75f;
};

namespace UE::Dataflow::Private
{
	void RegisterVolumeRenderableTypes();
}
