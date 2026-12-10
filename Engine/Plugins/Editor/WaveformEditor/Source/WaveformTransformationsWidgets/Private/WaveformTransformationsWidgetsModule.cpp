// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WaveformTransformationsWidgetsModule.h"

#include "Modules/ModuleManager.h"
#include "WaveformTransformationLog.h"
#include "WaveformTransformationFade.h"
#include "WaveformTransformationFadeRenderer.h"
#include "WaveformTransformationMarkers.h"
#include "WaveformTransformationMarkersRenderer.h"
#include "WaveformTransformationRendererMapper.h"
#include "WaveformTransformationTrimFade.h"
#include "WaveformTransformationTrimFadeRenderer.h"

void FWaveformTransformationsWidgetsModule::StartupModule()
{
	FWaveformTransformationRendererMapper& RendererMapper = FWaveformTransformationRendererMapper::Get();
	RendererMapper.RegisterRenderer<FWaveformTransformationFadeRenderer>(UWaveformTransformationFade::StaticClass());
	RendererMapper.RegisterRenderer<FWaveformTransformationTrimFadeRenderer>(UWaveformTransformationTrimFade::StaticClass());
	RendererMapper.RegisterRenderer<FWaveformTransformationMarkerRenderer>(UWaveformTransformationMarkers::StaticClass()); 
}

void FWaveformTransformationsWidgetsModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FWaveformTransformationsWidgetsModule, WaveformTransformationsWidgets)