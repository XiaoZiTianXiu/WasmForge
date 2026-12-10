// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Engine/Texture.h"
#include "LensData.h"

#include "CameraCalibrationEditorCommon.generated.h"


/** Container of distortion data to use instanced customization to show parameter struct defined by the model */
USTRUCT()
struct FDistortionInfoContainer
{
	GENERATED_BODY()

public:

	/** Distortion parameters */
	UPROPERTY(EditAnywhere, Category = "Distortion", meta = (ShowOnlyInnerProperties))
	FDistortionInfo DistortionInfo;
};

/** Holds the last FIZ data that was evaluated */
struct FCachedFIZData
{
	TOptional<float> RawFocus;
	TOptional<float> RawIris;
	TOptional<float> RawZoom;

	TOptional<float> EvaluatedFocus;
	TOptional<float> EvaluatedIris;
	TOptional<float> EvaluatedZoom;
};

