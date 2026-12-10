// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LevelSequenceSpawnRegister.h"

#define UE_API TEMPLATESEQUENCE_API

/** Movie scene spawn register that knows how to handle spawning objects (actors) for a template sequence  */
class FTemplateSequenceSpawnRegister : public FLevelSequenceSpawnRegister
{
public:

	UE_API FTemplateSequenceSpawnRegister();
};

#undef UE_API
