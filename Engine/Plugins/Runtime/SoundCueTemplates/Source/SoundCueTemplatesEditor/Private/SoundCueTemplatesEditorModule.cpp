// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SoundCueTemplatesEditorModule.h"

#include "ToolMenus.h"

void FSoundCueTemplatesEditorModule::StartupModule()
{
	LLM_SCOPE(ELLMTag::AudioMisc);
}

void FSoundCueTemplatesEditorModule::ShutdownModule()
{
	LLM_SCOPE(ELLMTag::AudioMisc);
	UToolMenus::UnregisterOwner(UE_MODULE_NAME);
}

IMPLEMENT_MODULE(FSoundCueTemplatesEditorModule, SoundCueTemplatesEditor);
