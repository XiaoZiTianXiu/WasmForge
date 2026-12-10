// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LayerWeightDecorationEditor.h"

#include "MovieSceneLayerWeightDecoration.h"

namespace UE::Sequencer
{
	UClass* FLayerWeightDecorationEditor::GetDecorationClass() const
	{
		return UMovieSceneLayerWeightDecoration::StaticClass();
	}

	TSharedPtr<ISequencerSection> FLayerWeightDecorationEditor::MakeSectionInterface(UMovieSceneSection& Section, UMovieSceneTrack& OwningTrack, FGuid ObjectBinding)
	{
		return MakeShared<FSequencerSection>(Section);
	}
}
