// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"


struct FComposureUtils
{

/* Disables the showflags to a scene capture post processing only. */
COMPOSURE_API static void SetEngineShowFlagsForPostprocessingOnly(struct FEngineShowFlags& InOutEngineShowflags);


/** Returns the red and green channel fringe factors from percentage of chromatic aberration. */
COMPOSURE_API static FVector2D GetRedGreenUVFactorsFromChromaticAberration(float ChromaticAberrationAmount);

};
