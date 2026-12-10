// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConversationToolset.h"

#include "Modules/ModuleManager.h"

/*virtual*/ void FConversationToolsetModule::StartupModule()
{
}

/*virtual*/ void FConversationToolsetModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FConversationToolsetModule, ConversationToolset);
DEFINE_LOG_CATEGORY(LogConversationToolset);
