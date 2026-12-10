// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneSequenceEditor.h"
#include "Modules/ModuleManager.h"
#include "MovieSceneSequence.h"
#include "ISequencerModule.h"
#include "BlueprintActionDatabase.h"

FMovieSceneSequenceEditor* FMovieSceneSequenceEditor::Find(UMovieSceneSequence* InSequence)
{
	ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer");
	return InSequence ? SequencerModule.FindSequenceEditor(InSequence->GetClass()) : nullptr;
}

bool FMovieSceneSequenceEditor::SupportsEvents(UMovieSceneSequence* InSequence) const
{
	return CanCreateEvents(InSequence);
}

bool FMovieSceneSequenceEditor::SupportsDirectorBlueprint(UMovieSceneSequence* InSequence) const
{
	return CanCreateDirectorBlueprint(InSequence);
}

UBlueprint* FMovieSceneSequenceEditor::FindDirectorBlueprint(UMovieSceneSequence* Sequence) const
{
	return GetBlueprintForSequence(Sequence);
}

UBlueprint* FMovieSceneSequenceEditor::GetOrCreateDirectorBlueprint(UMovieSceneSequence* Sequence) const
{
	if (!SupportsDirectorBlueprint(Sequence))
	{
		return nullptr;
	}

	UBlueprint* Blueprint = GetBlueprintForSequence(Sequence);
	if (!Blueprint)
	{
		Blueprint = CreateBlueprintForSequence(Sequence);

		// This asset now has a blueprint where before it did not: refresh asset actions for this asset
		UObject* AssetObject = Sequence;
		while (AssetObject)
		{
			if (AssetObject->IsAsset())
			{
				break;
			}
			AssetObject = AssetObject->GetOuter();
		}

		if (AssetObject)
		{
			FBlueprintActionDatabase::Get().RefreshAssetActions(AssetObject);
		}
	}
	return Blueprint;
}
