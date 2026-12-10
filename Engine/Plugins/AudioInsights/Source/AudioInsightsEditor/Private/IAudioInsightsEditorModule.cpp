// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "IAudioInsightsEditorModule.h"

#include "AudioInsightsEditorModule.h"
#include "Modules/ModuleManager.h"

IAudioInsightsTraceModule& IAudioInsightsEditorModule::GetTraceModule()
{
	IAudioInsightsEditorModule& AudioInsightsModule = static_cast<IAudioInsightsEditorModule&>(UE::Audio::Insights::FAudioInsightsEditorModule::GetChecked());
	return AudioInsightsModule.GetTraceModule();
}

bool IAudioInsightsEditorModule::IsModuleLoaded()
{
	return UE::Audio::Insights::FAudioInsightsEditorModule::IsModuleLoaded();
}

IAudioInsightsEditorModule& IAudioInsightsEditorModule::GetChecked()
{
	return static_cast<IAudioInsightsEditorModule&>(UE::Audio::Insights::FAudioInsightsEditorModule::GetChecked());
}
