// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"
#include "MovieSceneSectionScriptingTypes.generated.h"

/** Which transform channels a section animates. Each field enables one channel. */
USTRUCT(MinimalAPI, meta=(PythonType))
struct FMovieSceneScriptingTransformChannels
{
	GENERATED_BODY()

	UPROPERTY(meta=(PythonReadWrite))
	bool bTranslationX = false;

	UPROPERTY(meta=(PythonReadWrite))
	bool bTranslationY = false;

	UPROPERTY(meta=(PythonReadWrite))
	bool bTranslationZ = false;

	UPROPERTY(meta=(PythonReadWrite))
	bool bRotationX = false;

	UPROPERTY(meta=(PythonReadWrite))
	bool bRotationY = false;

	UPROPERTY(meta=(PythonReadWrite))
	bool bRotationZ = false;

	UPROPERTY(meta=(PythonReadWrite))
	bool bScaleX = false;

	UPROPERTY(meta=(PythonReadWrite))
	bool bScaleY = false;

	UPROPERTY(meta=(PythonReadWrite))
	bool bScaleZ = false;

	/** The section's manual weight channel. */
	UPROPERTY(meta=(PythonReadWrite))
	bool bWeight = false;
};

/** How a skeletal animation section's root motion is matched to its neighboring section. */
USTRUCT(MinimalAPI, meta=(PythonType))
struct FMovieSceneSkeletalAnimationMatchSettings
{
	GENERATED_BODY()

	/** Bone whose transform is matched. Must exist in the skeleton of both animations. */
	UPROPERTY(meta=(PythonReadWrite))
	FName BoneName;

	/** Match to the previous section on the track when true, otherwise to the next section. */
	UPROPERTY(meta=(PythonReadWrite))
	bool bMatchWithPrevious = true;

	/** Match the X and Y translation of the bone. */
	UPROPERTY(meta=(PythonReadWrite))
	bool bMatchTranslation = true;

	/** Also match the Z translation; only used when bMatchTranslation is set. */
	UPROPERTY(meta=(PythonReadWrite))
	bool bMatchIncludeZHeight = false;

	UPROPERTY(meta=(PythonReadWrite))
	bool bMatchRotationYaw = true;

	UPROPERTY(meta=(PythonReadWrite))
	bool bMatchRotationPitch = false;

	UPROPERTY(meta=(PythonReadWrite))
	bool bMatchRotationRoll = false;
};
