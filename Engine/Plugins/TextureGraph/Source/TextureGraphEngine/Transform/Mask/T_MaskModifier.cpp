// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "T_MaskModifier.h"
#include "Job/JobBatch.h"
#include "Transform/Utility/T_MinMax.h"

IMPLEMENT_GLOBAL_SHADER(FSH_BrightnessMaskModifier, "/Plugin/TextureGraph/Mask/MaskModifier.usf", "FSH_MaskModifier", SF_Pixel);
IMPLEMENT_GLOBAL_SHADER(FSH_ClampMaskModifier, "/Plugin/TextureGraph/Mask/MaskModifier.usf", "FSH_MaskModifier", SF_Pixel);
IMPLEMENT_GLOBAL_SHADER(FSH_InvertMaskModifier, "/Plugin/TextureGraph/Mask/MaskModifier.usf", "FSH_MaskModifier", SF_Pixel);
IMPLEMENT_GLOBAL_SHADER(FSH_NormalizeMaskModifier, "/Plugin/TextureGraph/Mask/MaskModifier.usf", "FSH_MaskModifier", SF_Pixel);
IMPLEMENT_GLOBAL_SHADER(FSH_GradientRemapMaskModifier, "/Plugin/TextureGraph/Mask/MaskModifier.usf", "FSH_MaskModifier", SF_Pixel);
IMPLEMENT_GLOBAL_SHADER(FSH_PosterizeMaskModifier, "/Plugin/TextureGraph/Mask/MaskModifier.usf", "FSH_MaskModifier", SF_Pixel);



T_MaskModifier::T_MaskModifier()
{
}

T_MaskModifier::~T_MaskModifier()
{
}

