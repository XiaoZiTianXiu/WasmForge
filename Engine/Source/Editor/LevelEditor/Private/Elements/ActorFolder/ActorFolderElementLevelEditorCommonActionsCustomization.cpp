// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ActorFolderElementLevelEditorCommonActionsCustomization.h"

#include "HAL/IConsoleManager.h"

bool FActorFolderElementLevelEditorCommonActionsCustomization::IsCopyCapable() const
{
	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("TEDS.Feature.Folders.TypedElements"));
	
	return CVar && CVar->GetBool();
}
