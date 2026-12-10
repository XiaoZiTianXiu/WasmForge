// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/LevelSequenceEditorSpawnRegister.h"

/** Movie scene spawn register that knows how to handle spawning objects (actors) for a template sequence  */
class FTemplateSequenceEditorSpawnRegister : public FLevelSequenceEditorSpawnRegister
{
#if WITH_EDITOR
	virtual bool CanConvertSpawnableToPossessable(FMovieSceneSpawnable& Spawnable) const override;
#endif
};
