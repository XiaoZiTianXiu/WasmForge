// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovieSceneSequenceEditor.h"

struct FAvaSequenceEditor : FMovieSceneSequenceEditor
{
private:
	//~ Begin FMovieSceneSequenceEditor
	virtual bool CanCreateEvents(UMovieSceneSequence* InSequence) const override;
	virtual bool CanCreateDirectorBlueprint(UMovieSceneSequence* InSequence) const override;
	virtual UBlueprint* GetBlueprintForSequence(UMovieSceneSequence* InSequence) const override;
	virtual UBlueprint* CreateBlueprintForSequence(UMovieSceneSequence* InSequence) const override;
	//~ End FMovieSceneSequenceEditor
};
