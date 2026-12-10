// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "T_BlendWithHeightMask.h"
#include "Job/JobArgs.h"
#include "2D/TargetTextureSet.h"
#include "FxMat/MaterialManager.h"
#include "TextureGraphEngine.h"
#include "Job/JobBatch.h"
#include "Model/Mix/MixInterface.h"
#include "Model/Mix/MixSettings.h"

IMPLEMENT_GLOBAL_SHADER(FSH_NormalBlendWithHeightMask, "/Plugin/TextureGraph/Mask/Blend/NormalBlendWithHeightMask.usf", "FSH_NormalBlend", SF_Pixel);


//////////////////////////////////////////////////////////////////////////
template <>
void SetupDefaultParameters(FSH_NormalBlendWithHeightMask::FParameters& params) {
	FStandardSamplerStates_Setup(params.SamplerStates);
}

TiledBlobPtr MaxSizeBlob(const TiledBlobPtr lhs, const TiledBlobPtr rhs)
{
	return	(lhs->GetDescriptor().Size() > rhs->GetDescriptor().Size()) ? lhs : rhs;
}

