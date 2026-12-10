// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Options/GLTFProxyOptions.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GLTFProxyOptions)

UGLTFProxyOptions::UGLTFProxyOptions(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ResetToDefault();
}

void UGLTFProxyOptions::ResetToDefault()
{
	bBakeMaterialInputs = true;
	bUseThinTranslucentShadingModel = false;
	DefaultMaterialBakeSize = FGLTFMaterialBakeSize::Default;
	DefaultMaterialBakeFilter = TF_Trilinear;
	DefaultMaterialBakeTiling = TA_Wrap;
}
