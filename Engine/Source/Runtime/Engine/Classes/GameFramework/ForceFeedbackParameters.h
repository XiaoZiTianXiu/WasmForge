// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "ForceFeedbackParameters.generated.h"

/** This structure is used to pass arguments to ClientPlayForceFeedback() client RPC function */
USTRUCT()
struct FForceFeedbackParameters
{
	GENERATED_BODY()

		FForceFeedbackParameters()
		: bLooping(false)
		, bIgnoreTimeDilation(false)
		, bPlayWhilePaused(false)
	{}

	UPROPERTY()
		FName Tag;

	UPROPERTY()
		bool bLooping;

	UPROPERTY()
		bool bIgnoreTimeDilation;

	UPROPERTY()
		bool bPlayWhilePaused;
};
