// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Core/CameraNode.h"
#include "Core/CameraParameters.h"
#include "Engine/Scene.h"

#include "PostProcessCameraNode.generated.h"

/**
 * A camera node that adds post-process settings on the evaluated camera.
 */
UCLASS(MinimalAPI, meta=(CameraNodeCategories="Common,Rendering"))
class UPostProcessCameraNode : public UCameraNode
{
	GENERATED_BODY()

protected:

	// UCameraNode interface.
	virtual FCameraNodeEvaluatorPtr OnBuildEvaluator(FCameraNodeEvaluatorBuilder& Builder) const override;

public:

	/** The post-process settings to set on the output camera pose. */
	UPROPERTY(EditAnywhere, Category="Rendering", meta=(CameraContextData=true))
	FPostProcessSettings PostProcessSettings;

	UPROPERTY()
	FCameraContextDataID PostProcessSettingsDataID;
};

