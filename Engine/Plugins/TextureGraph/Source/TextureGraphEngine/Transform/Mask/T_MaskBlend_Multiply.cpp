// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "T_MaskBlend_Multiply.h"
#include "FxMat/MaterialManager.h"
#include "Job/JobBatch.h"

IMPLEMENT_GLOBAL_SHADER(FSH_MaskBlend_Multiply, "/Plugin/TextureGraph/Mask/Blend/MaskBlend_Multiply.usf", "FSH_MaskBlend_Multiply", SF_Pixel);

template <>
void SetupDefaultParameters(FSH_MaskBlend_Multiply::FParameters& params) {
	FStandardSamplerStates_Setup(params.SamplerStates);
}

//////////////////////////////////////////////////////////////////////////
T_MaskBlend_Multiply::T_MaskBlend_Multiply()
{
}

T_MaskBlend_Multiply::~T_MaskBlend_Multiply()
{
}
