// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "T_NormalMask.h"
#include "FxMat/MaterialManager.h"
#include "Job/JobBatch.h"

IMPLEMENT_GLOBAL_SHADER(FSH_NormalMask, "/Plugin/TextureGraph/Mask/NormalMask.usf", "FSH_NormalMask", SF_Pixel);
template <>
void SetupDefaultParameters(FSH_NormalMask::FParameters& params) {
	FStandardSamplerStates_Setup(params.SamplerStates);
}

T_NormalMask::T_NormalMask()
{
}

T_NormalMask::~T_NormalMask()
{
}

