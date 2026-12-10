// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"
#include "AssetActionUtility.h"

#include "SubtitleMigrationUtility.generated.h"

// Asset Action Utility class for migrating subtitles
// Associated asset SubtitleMigrationAction.uasset required to show up in editor.
UCLASS()
class USubtitleMigrationUtility : public UAssetActionUtility
{
	GENERATED_BODY()

private:
	const static FString UndoContext;

public:
	USubtitleMigrationUtility();

	// Creates a Subtitle asset (with one blank cue) next to each selected Sound, if it doesn't already reference one,
	// and attaches a subtitle reference to the Sound.
	UFUNCTION(CallInEditor, Category = "Subtitles")
	void AddBlankSubtitle();

	// Empties the legacy FSubtitleCue array on selected SoundWaves, but only once they reference a Subtitle asset.
	UFUNCTION(CallInEditor, Category = "Subtitles")
	void RemoveLegacySubtitles();

	// Converts the legacy FSubtitleCue array on selected SoundWaves into a referenced Subtitle asset.
	UFUNCTION(CallInEditor, Category = "Subtitles")
	void ConvertLegacySubtitles();

	// Migrates legacy embedded USubtitleAssetUserData on selected Sounds into a referenced USubtitleAsset, then removes
	// the embedded data. This is the supported path off the deprecated inline-AssetUserData representation.
	UFUNCTION(CallInEditor, Category = "Subtitles")
	void MigrateEmbeddedSubtitlesToAsset();

	// For selected localized SoundWaves missing a subtitle reference, copies the reference from their default-language
	// source Wave. Use to retroactively fix localized Waves imported before the reference workflow existed.
	UFUNCTION(CallInEditor, Category = "Subtitles")
	void FixLocalizedSubtitleWaves();

	// For selected Level Sequences, repoints any subtitle Sequencer sections that still reference a legacy standalone
	// USubtitleAssetUserData (preserved on load via CoreRedirect) onto an equivalent USubtitleAsset. A single migrated
	// asset is created per legacy asset across the run, so sections that shared a legacy asset stay shared.
	UFUNCTION(CallInEditor, Category = "Subtitles")
	void FixSubtitleSequencerSections();

	// For each selected standalone (deprecated) USubtitleAssetUserData asset, creates an equivalent USubtitleAsset sibling
	// (<Name>_Asset) with the cues copied across. Reuses an already-migrated asset if one exists, so this converges with
	// FixSubtitleSequencerSections. Repoint any referencers (e.g. test fixtures) at the new asset afterwards.
	UFUNCTION(CallInEditor, Category = "Subtitles")
	void ConvertStandaloneSubtitleAssets();
};
