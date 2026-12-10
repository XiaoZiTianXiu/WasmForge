// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SynthesisModule.h"

#include "Modules/ModuleManager.h"
#include "UI/SynthSlateStyle.h"

DEFINE_LOG_CATEGORY(LogSynthesis);

IMPLEMENT_MODULE(FSynthesisModule, Synthesis)

void FSynthesisModule::StartupModule()
{
	LLM_SCOPE(ELLMTag::AudioSynthesis);
	FSynthSlateStyleSet::Initialize();

	FModuleManager::Get().LoadModuleChecked(TEXT("SignalProcessing"));
}

void FSynthesisModule::ShutdownModule()
{
	LLM_SCOPE(ELLMTag::AudioSynthesis);
	FSynthSlateStyleSet::Shutdown();
}


