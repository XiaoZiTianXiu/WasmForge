// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "T_PatternMask.h"
#include "Job/JobArgs.h"
#include "TextureGraphEngine.h"
#include "2D/TargetTextureSet.h"
#include "3D/RenderMesh.h"
#include "FxMat/MaterialManager.h"
#include "Job/JobBatch.h"
#include "Helper/GraphicsUtil.h"
#include "Model/Mix/MixInterface.h"
#include "Model/Mix/MixSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(T_PatternMask)

IMPLEMENT_GLOBAL_SHADER(FSH_PatternMask, "/Plugin/TextureGraph/Mask/PatternMask.usf", "FSH_PatternMask", SF_Pixel);

T_PatternMask::T_PatternMask()
{
}

T_PatternMask::~T_PatternMask()
{
}

