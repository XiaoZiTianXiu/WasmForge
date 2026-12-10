// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "T_NoiseMask.h"
#include "FxMat/MaterialManager.h"
#include "Job/JobBatch.h"

#include <iostream>
#include <string>

#include UE_INLINE_GENERATED_CPP_BY_NAME(T_NoiseMask)
IMPLEMENT_GLOBAL_SHADER(FSH_NoiseMask, "/Plugin/TextureGraph/Mask/NoiseMask.usf", "FSH_NoiseMask", SF_Pixel);

T_NoiseMask::T_NoiseMask()
{
}

T_NoiseMask::~T_NoiseMask()
{
}

