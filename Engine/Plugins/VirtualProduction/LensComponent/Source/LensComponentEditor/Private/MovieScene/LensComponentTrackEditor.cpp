// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LensComponentTrackEditor.h"

#include "LevelSequence.h"

#define LOCTEXT_NAMESPACE "LensComponentTrackEditor"

TSharedRef<ISequencerTrackEditor> FLensComponentTrackEditor::CreateTrackEditor(TSharedRef<ISequencer> InSequencer)
{
	return MakeShared<FLensComponentTrackEditor>(InSequencer);
}

FText FLensComponentTrackEditor::GetDisplayName() const
{
	return LOCTEXT("LensComponentTrackEditor_DisplayName", "Lens");
}

bool FLensComponentTrackEditor::SupportsSequence(UMovieSceneSequence* InSequence) const
{
	if (!InSequence || InSequence->IsTrackSupported(UMovieSceneLensComponentTrack::StaticClass()) == ETrackSupport::NotSupported)
	{
		return false;
	}

	return InSequence->IsA(ULevelSequence::StaticClass());
}

bool FLensComponentTrackEditor::SupportsType(TSubclassOf<UMovieSceneTrack> Type) const
{
	return (Type == UMovieSceneLensComponentTrack::StaticClass());
}

#undef LOCTEXT_NAMESPACE
