// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameplayTasksEditorModule.h"

#include "CoreGlobals.h"
#include "Misc/AssertionMacros.h"

//////////////////////////////////////////////////////////////////////////
// FCharacterAIModule

class FGameplayTasksEditorModule : public IGameplayTasksEditorModule
{
public:
	virtual void StartupModule() override
	{
		check(GConfig);
	}

	virtual void ShutdownModule() override
	{
	}
};

//////////////////////////////////////////////////////////////////////////

IMPLEMENT_MODULE(FGameplayTasksEditorModule, GameplayTasksEditor);
