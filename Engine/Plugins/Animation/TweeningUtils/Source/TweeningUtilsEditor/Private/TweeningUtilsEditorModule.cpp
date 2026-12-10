// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TweeningUtilsEditorModule.h"

#include "TweeningUtilsCommands.h"
#include "TweeningUtilsStyle.h"

namespace UE::TweeningUtilsEditor
{
void FTweeningUtilsEditorModule::StartupModule()
{
	FTweeningUtilsCommands::Register();
	FTweeningUtilsStyle::Get();
}

void FTweeningUtilsEditorModule::ShutdownModule()
{
	FTweeningUtilsCommands::Unregister();
}
	
IMPLEMENT_MODULE(FTweeningUtilsEditorModule, TweeningUtilsEditor)
}

	