// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CharacterAIModule.h"
#include "Modules/ModuleManager.h"
#include "CharacterAIPrivate.h"

//////////////////////////////////////////////////////////////////////////
// FCharacterAIModule

class FCharacterAIModule : public ICharacterAIModuleInterface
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

IMPLEMENT_MODULE(FCharacterAIModule, CharacterAI);
DEFINE_LOG_CATEGORY(LogCharacterAI);
