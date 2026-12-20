// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VoiceChatWasmModule.h"
#include "VoiceChatWasm.h"
#include "VoiceChatWasmLog.h"
#include "Features/IModularFeatures.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogVoiceChatWasm);

IMPLEMENT_MODULE(FVoiceChatWasmModule, VoiceChatWasm);

void FVoiceChatWasmModule::StartupModule()
{
	VoiceChat = MakeShared<FVoiceChatWasm, ESPMode::ThreadSafe>();
	IModularFeatures::Get().RegisterModularFeature(IVoiceChat::GetModularFeatureName(), VoiceChat.Get());
}

void FVoiceChatWasmModule::ShutdownModule()
{
	if (VoiceChat.IsValid())
	{
		IModularFeatures::Get().UnregisterModularFeature(IVoiceChat::GetModularFeatureName(), VoiceChat.Get());
		VoiceChat->Uninitialize();
		VoiceChat.Reset();
	}
}
