// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerScripting.h"
#include "Modules/ModuleManager.h"
#include "SequencerScriptingAccess.h"

#define LOCTEXT_NAMESPACE "FSequencerScriptingModule"

void FSequencerScriptingModule::StartupModule()
{
}

void FSequencerScriptingModule::ShutdownModule()
{
	UE::SequencerScripting::ShutdownAssetAccessCache();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FSequencerScriptingModule, SequencerScripting)
