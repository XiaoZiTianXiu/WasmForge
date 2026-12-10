// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "T_Displacement.h"
#include "FxMat/MaterialManager.h"
#include "Job/JobBatch.h"

IMPLEMENT_GLOBAL_SHADER(FSH_LayerDisplacement, "/Plugin/TextureGraph/Layer/Layer_Displacement.usf", "FSH_Displacement", SF_Pixel);

T_Displacement::T_Displacement()
{
}

T_Displacement::~T_Displacement()
{
}
template <>
void SetupDefaultParameters(FSH_LayerDisplacement::FParameters& params) {
	FStandardSamplerStates_Setup(params.SamplerStates);
}

