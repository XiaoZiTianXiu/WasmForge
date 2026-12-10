// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SubtitleMigrationUtility.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "EditorUtilityLibrary.h"
#include "Engine/Engine.h"
#include "LevelSequence.h"
#include "Logging/StructuredLog.h"
#include "MovieScene.h"
#include "MovieSceneSubtitleSection.h"
#include "MovieSceneSubtitlesTrack.h"
#include "MovieSceneTrack.h"
#include "Sound/SoundWave.h"
#include "SubtitlesAndClosedCaptionsModule.h"
#include "Subtitles/SubtitlesAndClosedCaptionsDelegates.h"
#include "Subtitles/SubtitlesAndClosedCaptionsTypes.h"
#include "UObject/Package.h"

const FString USubtitleMigrationUtility::UndoContext = TEXT("SubtitleMigration");

namespace
{
#if WITH_EDITOR
	// Returns the USubtitleAsset already referenced by SelectedSound, or creates a new one in a sibling package and
	// attaches a USubtitleReferenceAssetUserData pointing at it. Returns nullptr on failure.
	USubtitleAsset* GetOrCreateSubtitleAssetForSound(USoundBase* SelectedSound)
	{
		if (!IsValid(SelectedSound))
		{
			return nullptr;
		}

		// Reuse the existing referenced asset if the sound already has a valid reference.
		USubtitleReferenceAssetUserData* Reference =
			Cast<USubtitleReferenceAssetUserData>(SelectedSound->GetAssetUserDataOfClass(USubtitleReferenceAssetUserData::StaticClass()));
		if (Reference && IsValid(Reference->SubtitleAsset))
		{
			return Reference->SubtitleAsset;
		}

		// Create the Subtitle asset in a package alongside the sound (e.g. /Game/Audio/MySound -> /Game/Audio/MySound_Subtitle).
		const FString NameSuffix = TEXT("_Subtitle");
		const FString AssetName = SelectedSound->GetName() + NameSuffix;
		const FString PackagePath = SelectedSound->GetPackage()->GetPathName() + NameSuffix;

		// Reuse the Subtitle asset already on disk at this path if one exists (e.g. from a previous run, or a sibling sound
		// that was migrated earlier) instead of colliding with it - the CreatePackage/NewObject path below assumes the
		// package is new. The sound's own reference is still (re)pointed at it below.
		const FString ObjectPath = PackagePath + TEXT(".") + AssetName;
		USubtitleAsset* SubtitleAsset = LoadObject<USubtitleAsset>(nullptr, *ObjectPath, nullptr, LOAD_Quiet | LOAD_NoWarn);
		if (!SubtitleAsset)
		{
			UPackage* Package = CreatePackage(*PackagePath);
			if (!IsValid(Package))
			{
				UE_LOGFMT(LogSubtitlesAndClosedCaptions, Warning, "Couldn't create a package for the Subtitle asset at {Path}.", PackagePath);
				return nullptr;
			}

			SubtitleAsset = NewObject<USubtitleAsset>(Package, *AssetName, RF_Public | RF_Standalone);
			FAssetRegistryModule::AssetCreated(SubtitleAsset);
			SubtitleAsset->MarkPackageDirty();
		}

		// Attach (or reuse) a reference on the sound and point it at the asset.
		SelectedSound->Modify();
		if (!Reference)
		{
			SelectedSound->AddAssetUserDataOfClass(USubtitleReferenceAssetUserData::StaticClass());
			Reference = CastChecked<USubtitleReferenceAssetUserData>(SelectedSound->GetAssetUserDataOfClass(USubtitleReferenceAssetUserData::StaticClass()));
		}
		Reference->SubtitleAsset = SubtitleAsset;
		SelectedSound->MarkPackageDirty();

		return SubtitleAsset;
	}

	// Returns a USubtitleAsset equivalent to the legacy standalone USubtitleAssetUserData asset, creating one (alongside the
	// legacy asset, e.g. /Game/Subs/MySub -> /Game/Subs/MySub_Asset) on first request. Cache converges shared legacy assets
	// onto a single migrated asset. Returns nullptr on failure.
	USubtitleAsset* GetOrCreateSubtitleAssetFromLegacy(const USubtitleAssetUserData* LegacyUserData, TMap<const USubtitleAssetUserData*, USubtitleAsset*>& Cache)
	{
		if (!IsValid(LegacyUserData))
		{
			return nullptr;
		}

		if (USubtitleAsset** Existing = Cache.Find(LegacyUserData))
		{
			return *Existing;
		}

		const UPackage* LegacyPackage = LegacyUserData->GetPackage();
		if (!IsValid(LegacyPackage))
		{
			return nullptr;
		}

		const FString NameSuffix = TEXT("_Asset");
		const FString AssetName = LegacyUserData->GetName() + NameSuffix;
		const FString PackagePath = LegacyPackage->GetPathName() + NameSuffix;

		// Reuse an already-migrated asset at this path if one exists, so converting the standalone asset directly and
		// migrating a Sequencer section that referenced it converge on the same USubtitleAsset instead of duplicating.
		const FString ObjectPath = PackagePath + TEXT(".") + AssetName;
		if (USubtitleAsset* ExistingAsset = LoadObject<USubtitleAsset>(nullptr, *ObjectPath, nullptr, LOAD_Quiet | LOAD_NoWarn))
		{
			Cache.Add(LegacyUserData, ExistingAsset);
			return ExistingAsset;
		}

		UPackage* Package = CreatePackage(*PackagePath);
		if (!IsValid(Package))
		{
			UE_LOGFMT(LogSubtitlesAndClosedCaptions, Warning, "Couldn't create a package for the migrated Subtitle asset at {Path}.", PackagePath);
			return nullptr;
		}

		USubtitleAsset* NewSubtitleAsset = NewObject<USubtitleAsset>(Package, *AssetName, RF_Public | RF_Standalone);
		NewSubtitleAsset->Subtitles = LegacyUserData->Subtitles;
		FAssetRegistryModule::AssetCreated(NewSubtitleAsset);
		NewSubtitleAsset->MarkPackageDirty();

		Cache.Add(LegacyUserData, NewSubtitleAsset);
		return NewSubtitleAsset;
	}
#endif // WITH_EDITOR
}

USubtitleMigrationUtility::USubtitleMigrationUtility()
{
	SupportedClasses.Add(USoundBase::StaticClass());
	SupportedClasses.Add(ULevelSequence::StaticClass());
	SupportedClasses.Add(USubtitleAssetUserData::StaticClass());
}

void USubtitleMigrationUtility::AddBlankSubtitle()
{
#if WITH_EDITOR
	const TArray<UObject*> SelectedAssets = UEditorUtilityLibrary::GetSelectedAssetsOfClass(USoundBase::StaticClass());
	for (UObject* SelectedObject : SelectedAssets)
	{
		USoundBase* SelectedSound = Cast<USoundBase>(SelectedObject);
		if (!IsValid(SelectedSound))
		{
			continue;
		}

		if (USubtitleAsset* SubtitleAsset = GetOrCreateSubtitleAssetForSound(SelectedSound))
		{
			SubtitleAsset->Modify();
			SubtitleAsset->Subtitles.Add(FSubtitleAssetData());
			SubtitleAsset->MarkPackageDirty();
		}
	}
#endif
}

void USubtitleMigrationUtility::RemoveLegacySubtitles()
{
#if WITH_EDITOR
	if (GEngine)
	{
		// Setup transaction for undoing, and describe said action.
		const static FText Description = FText::FromString(TEXT("Remove legacy subtitles from SoundWaves."));
		GEngine->BeginTransaction(*UndoContext, Description, nullptr);

		const TArray<UObject*> SelectedAssets = UEditorUtilityLibrary::GetSelectedAssetsOfClass(USoundWave::StaticClass());
		for (UObject* SelectedObject : SelectedAssets)
		{
			if (!IsValid(SelectedObject))
			{
				continue;
			}

			// This tool supports other non-wave Soundbases for other actions, but only USoundWaves have subtitles to migrate in this fashion.
			USoundWave* SelectedSound = Cast<USoundWave>(SelectedObject);

			// Only empty out the legacy FSubtitleCue array once the wave references a Subtitle asset.
			if (IsValid(SelectedSound))
			{
				if (SelectedSound->HasAssetUserDataOfClass(USubtitleReferenceAssetUserData::StaticClass()))
				{
					SelectedSound->Modify();
					SelectedSound->Subtitles.Empty();
				}
				else
				{
					UE_LOGFMT(LogSubtitlesAndClosedCaptions, Warning, "Can't remove legacy subtitles: migrate them to the new system first with Convert Legacy Subtitles.");
				}
			}
			else
			{
				UE_LOGFMT(LogSubtitlesAndClosedCaptions, Warning, "Remove Legacy Subtitles can only be used on SoundWave assets.");
			}
		}

		GEngine->EndTransaction();
	}
#endif
}

void USubtitleMigrationUtility::ConvertLegacySubtitles()
{
#if WITH_EDITOR
	const TArray<UObject*> SelectedAssets = UEditorUtilityLibrary::GetSelectedAssetsOfClass(USoundWave::StaticClass());
	for (UObject* SelectedObject : SelectedAssets)
	{
		if (!IsValid(SelectedObject))
		{
			continue;
		}

		// This tool supports other non-wave Soundbases for other actions, but only USoundWaves have legacy FSubtitleCues to migrate.
		USoundWave* SelectedSound = Cast<USoundWave>(SelectedObject);
		if (!IsValid(SelectedSound))
		{
			UE_LOGFMT(LogSubtitlesAndClosedCaptions, Warning, "Convert Legacy Subtitles can only be used on SoundWave assets.");
			continue;
		}

		if (SelectedSound->Subtitles.IsEmpty())
		{
			continue;
		}

		USubtitleAsset* SubtitleAsset = GetOrCreateSubtitleAssetForSound(SelectedSound);
		if (!SubtitleAsset)
		{
			continue;
		}

		// Loop through all the legacy subtitles and add a new subtitle to the asset for each.
		SubtitleAsset->Modify();
		for (const FSubtitleCue& Cue : SelectedSound->Subtitles)
		{
			FSubtitleAssetData Data;
			Data.SubtitleType = ESubtitleType::Subtitle;
			Data.SubtitleDurationType = ESubtitleDurationType::UseSoundDuration;

			Data.Priority = SelectedSound->SubtitlePriority;
			Data.Text = Cue.Text;
			Data.StartOffset = Cue.Time;
			Data.Comment = SelectedSound->Comment; // While it looks like this is the sound's comment, the property is in the Subtitles category.
			SubtitleAsset->Subtitles.Add(Data);
		}
		SubtitleAsset->MarkPackageDirty();
	}
#endif
}

void USubtitleMigrationUtility::MigrateEmbeddedSubtitlesToAsset()
{
#if WITH_EDITOR
	const TArray<UObject*> SelectedAssets = UEditorUtilityLibrary::GetSelectedAssetsOfClass(USoundBase::StaticClass());
	for (UObject* SelectedObject : SelectedAssets)
	{
		USoundBase* SelectedSound = Cast<USoundBase>(SelectedObject);
		if (!IsValid(SelectedSound))
		{
			continue;
		}

		const USubtitleAssetUserData* LegacyData =
			Cast<USubtitleAssetUserData>(SelectedSound->GetAssetUserDataOfClass(USubtitleAssetUserData::StaticClass()));
		if (!LegacyData)
		{
			continue;
		}

		// Copy the cues into a (new or existing) referenced Subtitle asset before removing the embedded data.
		if (!LegacyData->Subtitles.IsEmpty())
		{
			USubtitleAsset* SubtitleAsset = GetOrCreateSubtitleAssetForSound(SelectedSound);
			if (!SubtitleAsset)
			{
				// Couldn't create the destination asset; leave the embedded data in place to avoid data loss.
				continue;
			}

			SubtitleAsset->Modify();
			SubtitleAsset->Subtitles.Append(LegacyData->Subtitles);
			SubtitleAsset->MarkPackageDirty();
		}

		// Drop the now-migrated (or empty) embedded data. LegacyData is invalidated by this call.
		SelectedSound->Modify();
		SelectedSound->RemoveUserDataOfClass(USubtitleAssetUserData::StaticClass());
		SelectedSound->MarkPackageDirty();
	}
#endif
}

void USubtitleMigrationUtility::FixLocalizedSubtitleWaves()
{
#if WITH_EDITOR
	const TArray<UObject*> SelectedAssets = UEditorUtilityLibrary::GetSelectedAssetsOfClass(USoundWave::StaticClass());
	int32 NumFixed = 0;
	for (UObject* SelectedObject : SelectedAssets)
	{
		USoundWave* SelectedSound = Cast<USoundWave>(SelectedObject);
		if (IsValid(SelectedSound) && SelectedSound->CopyLocalizedSubtitleUserDataFromSource())
		{
			SelectedSound->MarkPackageDirty();
			++NumFixed;
		}
	}

	UE_LOGFMT(LogSubtitlesAndClosedCaptions, Display, "Copied subtitle references onto {Count} localized SoundWave(s).", NumFixed);
#endif
}

void USubtitleMigrationUtility::FixSubtitleSequencerSections()
{
#if WITH_EDITOR
	const TArray<UObject*> SelectedAssets = UEditorUtilityLibrary::GetSelectedAssetsOfClass(ULevelSequence::StaticClass());

	// Converge shared legacy assets onto a single migrated USubtitleAsset across the whole run.
	TMap<const USubtitleAssetUserData*, USubtitleAsset*> MigratedAssets;
	int32 NumSectionsFixed = 0;

	// Repoints one section if it still carries a preserved legacy reference. Returns true if the section was modified.
	auto MigrateSection = [&MigratedAssets, &NumSectionsFixed](UMovieSceneSection* Section) -> bool
	{
		UMovieSceneSubtitleSection* SubtitleSection = Cast<UMovieSceneSubtitleSection>(Section);
		if (!SubtitleSection)
		{
			return false;
		}

		// Already migrated (has a USubtitleAsset) or never carried a legacy reference.
		const USubtitleAssetUserData* LegacyUserData = SubtitleSection->GetLegacySubtitleUserData();
		if (!LegacyUserData || IsValid(SubtitleSection->GetSubtitle()))
		{
			return false;
		}

		USubtitleAsset* MigratedAsset = GetOrCreateSubtitleAssetFromLegacy(LegacyUserData, MigratedAssets);
		if (!MigratedAsset)
		{
			return false;
		}

		SubtitleSection->Modify();
		SubtitleSection->ApplyMigratedSubtitle(*MigratedAsset);
		++NumSectionsFixed;
		return true;
	};

	for (UObject* SelectedObject : SelectedAssets)
	{
		ULevelSequence* LevelSequence = Cast<ULevelSequence>(SelectedObject);
		if (!IsValid(LevelSequence))
		{
			continue;
		}

		UMovieScene* MovieScene = LevelSequence->GetMovieScene();
		if (!IsValid(MovieScene))
		{
			continue;
		}

		bool bSequenceModified = false;

		// Subtitle tracks are added as root tracks, but also sweep object-binding tracks for robustness.
		auto MigrateTrack = [&MigrateSection, &bSequenceModified](UMovieSceneTrack* Track)
		{
			if (Cast<UMovieSceneSubtitlesTrack>(Track) == nullptr)
			{
				return;
			}
			for (UMovieSceneSection* Section : Track->GetAllSections())
			{
				bSequenceModified |= MigrateSection(Section);
			}
		};

		for (UMovieSceneTrack* Track : MovieScene->GetTracks())
		{
			MigrateTrack(Track);
		}
		// Call the const GetBindings() overload (non-const access is deprecated).
		const UMovieScene* ConstMovieScene = MovieScene;
		for (const FMovieSceneBinding& Binding : ConstMovieScene->GetBindings())
		{
			for (UMovieSceneTrack* Track : Binding.GetTracks())
			{
				MigrateTrack(Track);
			}
		}

		if (bSequenceModified)
		{
			LevelSequence->MarkPackageDirty();
		}
	}

	UE_LOGFMT(LogSubtitlesAndClosedCaptions, Display, "Repointed {Count} subtitle Sequencer section(s) onto migrated USubtitleAsset references.", NumSectionsFixed);
#endif
}

void USubtitleMigrationUtility::ConvertStandaloneSubtitleAssets()
{
#if WITH_EDITOR
	const TArray<UObject*> SelectedAssets = UEditorUtilityLibrary::GetSelectedAssetsOfClass(USubtitleAssetUserData::StaticClass());

	// Reused so that re-running, or converting an asset a Sequencer section also migrates, converges on one migrated asset.
	TMap<const USubtitleAssetUserData*, USubtitleAsset*> MigratedAssets;
	int32 NumConverted = 0;

	for (UObject* SelectedObject : SelectedAssets)
	{
		const USubtitleAssetUserData* LegacyAsset = Cast<USubtitleAssetUserData>(SelectedObject);
		if (!IsValid(LegacyAsset))
		{
			continue;
		}

		if (GetOrCreateSubtitleAssetFromLegacy(LegacyAsset, MigratedAssets))
		{
			++NumConverted;
		}
	}

	UE_LOGFMT(LogSubtitlesAndClosedCaptions, Display, "Converted {Count} standalone USubtitleAssetUserData asset(s) into USubtitleAsset.", NumConverted);
#endif
}
