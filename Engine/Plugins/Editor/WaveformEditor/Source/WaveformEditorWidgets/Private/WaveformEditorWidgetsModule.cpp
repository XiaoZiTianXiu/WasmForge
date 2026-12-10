// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WaveformEditorWidgetsModule.h"

#include "Modules/ModuleManager.h"
#include "WaveformEditorStyle.h"
#include "WaveformTransformationRendererMapper.h"

void FWaveformEditorWidgetsModule::StartupModule()
{
	// Initialize static style instance 
	FWaveformEditorStyle::Init();
	FWaveformTransformationRendererMapper::Init();
}

void FWaveformEditorWidgetsModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FWaveformEditorWidgetsModule, WaveformEditorWidgets)
