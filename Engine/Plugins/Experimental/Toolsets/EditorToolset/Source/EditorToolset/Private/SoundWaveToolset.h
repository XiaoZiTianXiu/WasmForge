// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "SoundWaveToolset.generated.h"

class UAsyncImportResult;
class USoundWave;

/**
 * Imports audio files as SoundWave assets, and exports SoundWave assets to WAV files on disk.
 */
UCLASS(BlueprintType, MinimalAPI)
class USoundWaveToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	//~ Begin UToolsetDefinition Interface
	virtual TArray<FName> GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition Interface

	/**
	 * Imports an audio file from disk as a SoundWave asset.
	 *
	 * Accepts the extensions SoundFactory declares: wav, aif, aiff, ogg, flac, opus, mp3.
	 *
	 * @param FolderPath The content-browser folder to create the asset in.
	 * @param AssetName The name of the new asset.
	 * @param SourceFile The absolute path to the source audio file on disk.
	 * @param bReplaceExisting Overwrite an existing SoundWave of the same name instead of failing.
	 * @param bSave Save the imported asset; otherwise it is left unsaved.
	 * @return A pending result that completes with the assets the import produced (typically a
	 *         single SoundWave).
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "SoundWaveToolset")
	static UAsyncImportResult* ImportFile(
		const FString& FolderPath, const FString& AssetName, const FString& SourceFile,
		bool bReplaceExisting = false, bool bSave = false);

	/**
	 * Exports a SoundWave to a .wav file on disk.
	 * @param SoundWave The SoundWave to export.
	 * @param FilePath The absolute path of the .wav file to write. Missing directories are created.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "SoundWaveToolset")
	static void ExportWav(USoundWave* SoundWave, const FString& FilePath);

	friend class FSoundWaveToolsetSpec;
};
