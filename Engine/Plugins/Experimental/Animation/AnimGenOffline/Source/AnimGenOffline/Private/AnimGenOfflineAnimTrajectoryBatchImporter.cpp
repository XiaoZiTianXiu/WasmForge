// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineAnimTrajectoryBatchImporter.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineImportedTrajectoryGenerator.h"
#include "AnimGenOfflineSplineActor.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "Animation/AnimSequence.h"
#include "ISequencer.h"
#include "MovieScene.h"
#include "MovieSceneFolder.h"
#include "MovieSceneSequence.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineAnimBatchTrajectoryImporter"

namespace
{
	// Remove everything CreateCharacter created, so a failed import leaves no orphaned
	// actors, bindings, sections, or folders behind in the movie scene.
	void CleanupPartialCharacter(ISequencer& Sequencer,
	                             const UE::AnimGenOffline::FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput&
	                             CreationOutput)
	{
		using namespace UE::AnimGenOffline;

		UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
		UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (!MovieScene)
		{
			return;
		}

		// RemoveRootFolder does not Modify() the movie scene itself, so do it here or undo misses it.
		MovieScene->Modify();
		FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(Sequencer, *MovieScene, CreationOutput.MainActorBinding);
		FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(Sequencer, *MovieScene, CreationOutput.SplineActorBinding);

		if (UMovieSceneFolder* Folder = CreationOutput.Folder.Get())
		{
			MovieScene->RemoveRootFolder(Folder);
		}
	}
}

bool UAnimGenOfflineAnimTrajectoryBatchImporter::IsReadyToImport() const
{
	return Super::IsReadyToImport() && !AnimSequences.IsEmpty();
}

int32 UAnimGenOfflineAnimTrajectoryBatchImporter::GetNumCharactersToImport() const
{
	return AnimSequences.Num();
}

bool UAnimGenOfflineAnimTrajectoryBatchImporter::CreateCharacter(ISequencer& Sequencer, int32 CharacterIndex, FGuid& OutGeneratorActorGuid,
                                                                 AActor*& OutRootActor, UMovieSceneFolder*& OutFolder)
{
	using namespace UE::AnimGenOffline;

	// Make sure the animation is loaded and ready. 
	const TSoftObjectPtr<UAnimSequence>& SoftAnimSequence = GetAnimSequence(CharacterIndex);
	UAnimSequence* AnimSequence = SoftAnimSequence.LoadSynchronous();
	if (!AnimSequence)
	{
		AnimGenOfflineLog(ELogVerbosity::Error, TEXT("Failed to load animation sequence '%s' during batch import"),
			*SoftAnimSequence.ToSoftObjectPath().ToString());
		return false;
	}
	AnimSequence->WaitOnExistingCompression();

	// Create the skeletal mesh actor and the spline actor as spawnables in the sequencer of the
	// currently opened level sequence in the editor.
	const FString SequencerFolderName = FString::Printf(TEXT("%s"), *AnimSequence->GetName());
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput CreationOutput;
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterInput CreationInput;
	CreationInput.SkeletalMesh = SkeletalMesh.LoadSynchronous();
	CreationInput.FolderName = SequencerFolderName;
	CreationInput.bAutoSelect = false;
	CreationInput.bAutoExpandFolder = false;
	CreationInput.bUseSplinePointRotation = true;
	CreationInput.bSpawnable = true;
	CreationInput.SplineColor = SplineColor;
	if (!FAnimGenOfflineEditorHelpers::CreateCharacter(CreationInput, CreationOutput))
	{
		AnimGenOfflineLog(ELogVerbosity::Error, TEXT("Failed to create character for anim sequence '%s' during batch import"),
			*SoftAnimSequence.ToSoftObjectPath().ToString());
		return false;
	}

	// Double check that everything created is valid.
	if (!CreationOutput.IsValid())
	{
		AnimGenOfflineLog(ELogVerbosity::Error, TEXT("Character couldn't be created."));
		CleanupPartialCharacter(Sequencer, CreationOutput);
		return false;
	}

	// Set the generator on the section by duplicating the provided generator.
	const UAnimGenOfflinePoseGenerator* NewGenerator = ConfigureSectionForPoseGenerator(*PoseGenerator, *CreationOutput.GeneratorSection);
	if (!NewGenerator)
	{
		AnimGenOfflineLog(ELogVerbosity::Error, TEXT("Character creation failed because the generator couldn't be created."));
		CleanupPartialCharacter(Sequencer, CreationOutput);
		return false;
	}

	// Set the output animation's path and name when exporting.
	const FString ExportAssetName = SoftAnimSequence.GetAssetName() + TEXT("_Exported");
	ConfigureExportSettings(*CreationOutput.GeneratorSection, ExportAssetName);

	// Set the trajectory generator to be an imported trajectory generator and configure it.
	UAnimGenOfflineImportedTrajectoryGenerator* TrajectoryGenerator = NewObject<UAnimGenOfflineImportedTrajectoryGenerator>(
		CreationOutput.GeneratorSection.Get(), NAME_None, RF_Transactional);
	check(TrajectoryGenerator);
	CreationOutput.GeneratorSection->SetTrajectoryGenerator(TrajectoryGenerator);
	TrajectoryGenerator->SetAnimSequence(SoftAnimSequence);

	// Generate the spline points by executing the imported trajectory generator that points to our animation.
	UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
	UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
	if (!MovieScene)
	{
		AnimGenOfflineLog(ELogVerbosity::Error, TEXT("No focused movie scene to generate the trajectory for anim '%s'"),
			*SoftAnimSequence.ToString());
		CleanupPartialCharacter(Sequencer, CreationOutput);
		return false;
	}
	UCineSplineComponent* SplineComponent = CreationOutput.SplineActor->GetSplineComponent();
	check(SplineComponent);
	if (!TrajectoryGenerator->GenerateTrajectorySpline(MovieScene, *SplineComponent, *CreationOutput.GeneratorSection, *CreationOutput.AttachSection))
	{
		AnimGenOfflineLog(ELogVerbosity::Error, TEXT("Failed to generate trajectory for section with anim '%s'"),
			*SoftAnimSequence.ToString());
		CleanupPartialCharacter(Sequencer, CreationOutput);
		return false;
	}

	// Inform other objects about the change.
	CreationOutput.GeneratorSection->MarkAsChanged();

	// Store outputs. SplineActor is the spawnable's live instance modified above. The base importer
	// hands it to RearrangeActors then pushes its state to the template via SaveDefaultSpawnableState.
	OutGeneratorActorGuid = CreationOutput.MainActorBinding;
	OutRootActor = CreationOutput.SplineActor.Get();
	OutFolder = CreationOutput.Folder.Get();

	return true;
}

void UAnimGenOfflineAnimTrajectoryBatchImporter::SetAnimSequences(TConstArrayView<TSoftObjectPtr<UAnimSequence>> InAnimSequences)
{
	AnimSequences = InAnimSequences;
}

int32 UAnimGenOfflineAnimTrajectoryBatchImporter::GetNumAnimSequences() const
{
	return AnimSequences.Num();
}

TSoftObjectPtr<UAnimSequence>& UAnimGenOfflineAnimTrajectoryBatchImporter::GetAnimSequence(int32 Index)
{
	check(AnimSequences.IsValidIndex(Index));
	return AnimSequences[Index];
}

#undef LOCTEXT_NAMESPACE
