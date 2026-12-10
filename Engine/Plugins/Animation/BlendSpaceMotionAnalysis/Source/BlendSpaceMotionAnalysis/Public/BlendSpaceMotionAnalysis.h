// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "RootMotionAnalysis.h"
#include "LocomotionAnalysis.h"
#include "BlendSpaceMotionAnalysis.generated.h"

#define UE_API BLENDSPACEMOTIONANALYSIS_API

//======================================================================================================================
UCLASS()
class UCachedMotionAnalysisProperties : public UCachedAnalysisProperties
{
	GENERATED_BODY()
public:
	EAnalysisRootMotionAxis RootMotionFunctionAxis = EAnalysisRootMotionAxis::Speed;
	EAnalysisLocomotionAxis LocomotionFunctionAxis = EAnalysisLocomotionAxis::Speed;
};

//======================================================================================================================
class FBlendSpaceMotionAnalysis : public IModuleInterface 
{
public:
	UE_API void StartupModule() override;
	UE_API void ShutdownModule() override;
};

#undef UE_API
