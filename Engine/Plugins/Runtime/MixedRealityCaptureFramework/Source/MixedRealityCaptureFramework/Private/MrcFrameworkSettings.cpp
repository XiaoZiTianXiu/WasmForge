// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MrcFrameworkSettings.h"

UMrcFrameworkSettings::UMrcFrameworkSettings(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, DefaulVideoSource(TEXT("/MixedRealityCaptureFramework/MrcVideoSource"))
	, DefaultVideoProcessingMat(TEXT("/MixedRealityCaptureFramework/M_MrcVideoProcessing"))
	, DefaultRenderTarget(TEXT("/MixedRealityCaptureFramework/T_MrcRenderTarget"))
	, DefaultDistortionDisplacementMap(TEXT("/Engine/EngineResources/Black"))
	, DefaulGarbageMatteMesh(TEXT("/MixedRealityCaptureFramework/SM_GarbageMattePlane"))
	, DefaulGarbageMatteMaterial(TEXT("/MixedRealityCaptureFramework/M_GarbageMatte"))
	, DefaulGarbageMatteTarget(TEXT("/MixedRealityCaptureFramework/T_MrcGarbageMatteRenderTarget"))
{}
