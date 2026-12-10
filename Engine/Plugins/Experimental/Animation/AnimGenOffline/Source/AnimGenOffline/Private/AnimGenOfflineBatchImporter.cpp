// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineBatchImporter.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "AnimGenOfflineResultsReport.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "Misc/ScopedSlowTask.h"
#include "MovieSceneFolder.h"
#include "MovieSceneSpawnRegister.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineBatchImporter"

void UAnimGenOfflineBatchImporter::Import(ISequencer& Sequencer)
{
	using namespace UE::AnimGenOffline;

	// Make sure we have a valid movie scene.
	if (!Sequencer.GetFocusedMovieSceneSequence() || !Sequencer.GetFocusedMovieSceneSequence()->GetMovieScene())
	{
		UE_LOGFMT(LogAnimGenOffline, Warning,
			"Import failed, because we have no focused movie sequence. Please make sure you opened a level sequence.");
		return;
	}

	// Make sure we have a skeletal mesh.
	if (!SkeletalMesh.LoadSynchronous())
	{
		FAnimGenOfflineEditorHelpers::ShowNotification(LOCTEXT("MissingSkeletalMesh", "Batch import cannot start as no skeletal mesh is set."),
			FText());
		return;
	}

	// Make sure we have set a generator.
	if (!PoseGenerator)
	{
		FAnimGenOfflineEditorHelpers::ShowNotification(
			LOCTEXT("MissingGeneratorOnImport", "Trajectory import cannot start as no generator has been selected or can be created."),
			FText());
		return;
	}

	// Make sure we have things to import.
	const int32 NumCharactersToImport = GetNumCharactersToImport();
	if (NumCharactersToImport == 0)
	{
		FAnimGenOfflineEditorHelpers::ShowNotification(
			LOCTEXT("NothingToImport", "Nothing to import."),
			FText());
		return;
	}

	TArray<AActor*> ActorsToReposition;
	TArray<FGuid> MainActorGuids;
	TArray<TWeakObjectPtr<UMovieSceneFolder>> CreatedFolders;
	ActorsToReposition.Reserve(NumCharactersToImport);
	MainActorGuids.Reserve(NumCharactersToImport);
	CreatedFolders.Reserve(NumCharactersToImport);

	// Now import each character.
	int32 NumFailedImports = 0;
	FScopedSlowTask Task(NumCharactersToImport, LOCTEXT("ImportSlowTaskTitle", "Importing"));
	Task.MakeDialog(false);
	for (int32 CharacterIndex = 0; CharacterIndex < NumCharactersToImport; ++CharacterIndex)
	{
		const FText Message = FText::Format(LOCTEXT("ImportProgressFormat", "Importing Character {0} / {1}"), CharacterIndex + 1,
			NumCharactersToImport);
		Task.EnterProgressFrame(1.0f, Message);

		// Try to create the character.
		AActor* RootActor = nullptr;
		FGuid SequencerGuid;
		UMovieSceneFolder* CreatedFolder = nullptr;
		if (CreateCharacter(Sequencer, CharacterIndex, SequencerGuid, RootActor, CreatedFolder))
		{
			ActorsToReposition.Add(RootActor);
			MainActorGuids.Add(SequencerGuid);
			CreatedFolders.Add(CreatedFolder);
		}
		else
		{
			// CreateCharacter overrides must clean up any partially created actors, bindings, or
			// sections before returning false.
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"UAnimGenOfflineBatchImporter::Import() - CreateCharacter failed for character index {CharacterIndex}",
				CharacterIndex);
			NumFailedImports++;
		}
	}

	// Rearrange the actors, which is changing their positions in the scene, so they don't overlap.
	if (bAutoArrange)
	{
		FAnimGenOfflineEditorHelpers::RearrangeActors(Sequencer, ActorsToReposition, MainActorGuids, Padding);
	}

	// Push each live actor's state back into its spawnable template. CreateCharacter and RearrangeActors
	// only mutate the instance, so without this the trajectory and transform are lost on reload. No-op for possessables.
	for (AActor* RepositionedActor : ActorsToReposition)
	{
		if (!RepositionedActor)
		{
			continue;
		}

		const FGuid BindingGuid = Sequencer.FindObjectId(*RepositionedActor, Sequencer.GetFocusedTemplateID());
		if (!BindingGuid.IsValid())
		{
			continue;
		}

		Sequencer.GetSpawnRegister().SaveDefaultSpawnableState(
			BindingGuid,
			/*BindingIndex=*/0,
			Sequencer.GetFocusedTemplateID(),
			Sequencer.GetSharedPlaybackState());
	}

	// Apply the editor's post-operation conveniences (rewind, auto-adjust play range, focus, zoom),
	// gated on the same settings as GenerateAllAnimations. Only runs when a character imported.
	if (NumCharactersToImport - NumFailedImports > 0)
	{
		TRange<FFrameNumber> PlayRange = TRange<FFrameNumber>::Empty();
		TArray<UAnimGenOfflineGeneratorSection*> ImportedSections;
		for (const FGuid& MainGuid : MainActorGuids)
		{
			ImportedSections.Reset();
			FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(Sequencer, MainGuid, ImportedSections);
			for (const UAnimGenOfflineGeneratorSection* Section : ImportedSections)
			{
				if (Section)
				{
					PlayRange = TRange<FFrameNumber>::Hull(PlayRange, Section->GetRange());
				}
			}
		}

		FAnimGenOfflineEditorHelpers::ApplyPostGenerationViewSettings(Sequencer, PlayRange);
	}

	Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);

	// Re-apply folder expansion as the very last UI action: per-iteration refresh and scroll side effects
	// from later characters can override the per-iteration state, so a final pass makes it stick uniformly.
	for (const TWeakObjectPtr<UMovieSceneFolder>& WeakFolder : CreatedFolders)
	{
		if (UMovieSceneFolder* Folder = WeakFolder.Get())
		{
			FAnimGenOfflineEditorHelpers::SetFolderExpansion(Sequencer, Folder, /*bExpand=*/false);
		}
	}

	FAnimGenOfflineResultsReport Report;
	Report.Header = LOCTEXT("ImportReportHeader", "Import results:");
	Report.SeeLogText = LOCTEXT("ImportFailedSeeLog", "See log for more details about the failed imports.");
	Report.NumTotal = NumCharactersToImport;
	Report.NumSucceeded = NumCharactersToImport - NumFailedImports;
	Report.NumFailed = NumFailedImports;

	// A report with failures stays up until dismissed so the log link cannot expire unread.
	Report.NotificationDuration = NumFailedImports > 0 ? 0.0f : 8.0f;
	Report.bShowDismissButton = NumFailedImports > 0;
	ShowResultsReport(Report);
}

void UAnimGenOfflineBatchImporter::PostInitProperties()
{
	Super::PostInitProperties();
	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		InitProperties();
	}
}

void UAnimGenOfflineBatchImporter::InitProperties()
{
	using namespace UE::AnimGenOffline;

	// Set the default generator.
	FAnimGenOfflineModule& EditorModule = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline");
	UAnimGenOfflinePoseGenerator* DefaultGenerator = EditorModule.CreateDefaultPoseGenerator(this);
	SetPoseGenerator(DefaultGenerator);

	// Set the default skeletal mesh, based on what the pose generator defines.
	UpdateSkeletalMeshFromPoseGenerator();

	// Set the default spline color.
	const UAnimGenOfflineEditorSettings* Settings = GetDefault<UAnimGenOfflineEditorSettings>();
	if (Settings)
	{
		SplineColor = Settings->GetDefaultSplineColor();
	}
}

void UAnimGenOfflineBatchImporter::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// When the user picks another pose generator, switch to the skeletal mesh that it defines.
	if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UAnimGenOfflineBatchImporter, PoseGenerator))
	{
		UpdateSkeletalMeshFromPoseGenerator();
	}
}

void UAnimGenOfflineBatchImporter::UpdateSkeletalMeshFromPoseGenerator()
{
	using namespace UE::AnimGenOffline;

	// Resolve the skeletal mesh through the generator's editor companion.
	USkeletalMesh* GenerationSkeletalMesh = nullptr;
	if (UAnimGenOfflinePoseGeneratorEditor* GeneratorEditor = FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(PoseGenerator))
	{
		GenerationSkeletalMesh = GeneratorEditor->GetGenerationSkeletalMesh();
	}

	// Fall back to the UEFN Mannequin if the generator doesn't supply a mesh.
	if (!GenerationSkeletalMesh)
	{
		GenerationSkeletalMesh = FAnimGenOfflineModule::GetUEFNSkeletalMesh();
	}

	if (!GenerationSkeletalMesh)
	{
		UE_LOGFMT(LogAnimGenOffline, Error,
			"UAnimGenOfflineBatchImporter::UpdateSkeletalMeshFromPoseGenerator() - Failed to resolve a skeletal mesh for the pose generator.");
	}
	SetSkeletalMesh(GenerationSkeletalMesh);
}

bool UAnimGenOfflineBatchImporter::IsReadyToImport() const
{
	// This runs from per-paint IsEnabled bindings, so it must not force a synchronous load. The
	// mesh is loaded on demand when the import actually starts.
	return !SkeletalMesh.IsNull() && GetPoseGenerator();
}

int32 UAnimGenOfflineBatchImporter::GetNumCharactersToImport() const
{
	UE_LOGFMT(LogAnimGenOffline, Error,
		"Please implement the GetNumCharactersToImport() inside your class derived from UAnimGenOfflineBatchImporter");
	checkNoEntry();
	return 0;
}

bool UAnimGenOfflineBatchImporter::CreateCharacter(ISequencer& Sequencer, int32 CharacterIndex, FGuid& OutGeneratorActorGuid, AActor*& OutRootActor,
                                                   UMovieSceneFolder*& OutFolder)
{
	return false;
}

void UAnimGenOfflineBatchImporter::SetPoseGenerator(UAnimGenOfflinePoseGenerator* InGenerator)
{
	PoseGenerator = InGenerator;
}

void UAnimGenOfflineBatchImporter::SetSkeletalMesh(USkeletalMesh* InSkeletalMesh)
{
	SkeletalMesh = InSkeletalMesh;
}

void UAnimGenOfflineBatchImporter::SetAutoArrange(bool bInAutoArrange)
{
	bAutoArrange = bInAutoArrange;
}

void UAnimGenOfflineBatchImporter::SetPadding(double InPadding)
{
	Padding = InPadding;
}

void UAnimGenOfflineBatchImporter::SetExportFolderPath(const FString& InExportFolderPath)
{
	ExportFolder.Path = InExportFolderPath;
}

void UAnimGenOfflineBatchImporter::SetExportStartAtOrigin(bool bInStartAtOrigin)
{
	bStartAtOrigin = bInStartAtOrigin;
}

void UAnimGenOfflineBatchImporter::SetIncludeInBatchExport(bool bInIncludeInBatchExport)
{
	bIncludeInBatchExport = bInIncludeInBatchExport;
}

bool UAnimGenOfflineBatchImporter::GetAutoArrange() const
{
	return bAutoArrange;
}

double UAnimGenOfflineBatchImporter::GetPadding() const
{
	return Padding;
}

FColor UAnimGenOfflineBatchImporter::GetSplineColor() const
{
	return SplineColor;
}

USkeletalMesh* UAnimGenOfflineBatchImporter::GetSkeletalMesh() const
{
	return SkeletalMesh.LoadSynchronous();
}

UAnimGenOfflinePoseGenerator* UAnimGenOfflineBatchImporter::GetPoseGenerator() const
{
	return PoseGenerator.Get();
}

const FDirectoryPath& UAnimGenOfflineBatchImporter::GetExportFolderPath() const
{
	return ExportFolder;
}

bool UAnimGenOfflineBatchImporter::GetExportStartAtOrigin() const
{
	return bStartAtOrigin;
}

bool UAnimGenOfflineBatchImporter::GetIncludeInBatchExport() const
{
	return bIncludeInBatchExport;
}

UAnimGenOfflinePoseGenerator* UAnimGenOfflineBatchImporter::ConfigureSectionForPoseGenerator(
	const UAnimGenOfflinePoseGenerator& InGenerator,
	UAnimGenOfflineGeneratorSection& GeneratorSection)
{
	GeneratorSection.Modify();

	UAnimGenOfflinePoseGenerator* NewGenerator = DuplicateObject<UAnimGenOfflinePoseGenerator>(&InGenerator, &GeneratorSection);
	GeneratorSection.SetPoseGenerator(NewGenerator);
	return NewGenerator;
}

void UAnimGenOfflineBatchImporter::ConfigureExportSettings(UAnimGenOfflineGeneratorSection& GeneratorSection, const FString& ExportAssetName) const
{
	FString ExportPath = GetExportFolderPath().Path;
	if (ExportPath.IsEmpty())
	{
		ExportPath = TEXT("/Game");
	}
	ExportPath += TEXT("/");
	ExportPath += FString::Printf(TEXT("%s.%s"), *ExportAssetName, *ExportAssetName);
	GeneratorSection.SetExportOutputAssetPath(ExportPath);
	GeneratorSection.SetStartAtOrigin(GetExportStartAtOrigin());
}

#undef LOCTEXT_NAMESPACE
