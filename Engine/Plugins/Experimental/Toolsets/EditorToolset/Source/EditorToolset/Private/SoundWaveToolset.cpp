// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SoundWaveToolset.h"

#include "Exporters/Exporter.h"
#include "Factories/SoundFactory.h"
#include "HAL/FileManager.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/Paths.h"
#include "Sound/SoundWave.h"
#include "ToolsetRegistry/AssetHelpers.h"

TArray<FName> USoundWaveToolset::GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	if (Provider->IsRestricted())
	{
		// Writes an arbitrary absolute path on disk, and Export is not a granted permission on
		// SoundWave.
		return {
			GET_FUNCTION_NAME_CHECKED(USoundWaveToolset, ExportWav)
		};
	}
	return {};
}

UAsyncImportResult* USoundWaveToolset::ImportFile(
	const FString& FolderPath, const FString& AssetName, const FString& SourceFile,
	bool bReplaceExisting, bool bSave)
{
	// This engine has no Interchange translator for audio, so unlike the texture and mesh
	// imports, the factory must be pinned for the actual import too, not just validation.
	// ImportAsset resolves this synchronously and completes the result immediately, since the
	// legacy factory-based path has no async entry point; its own internal
	// RequireFactorySupports check covers extension validation.
	USoundFactory* Factory = NewObject<USoundFactory>();
	return UE::ToolsetRegistry::ImportAsset(FolderPath, AssetName, SourceFile, Factory, /*Options=*/nullptr,
		bReplaceExisting, bSave, USoundWave::StaticClass());
}

void USoundWaveToolset::ExportWav(USoundWave* SoundWave, const FString& FilePath)
{
	if (!SoundWave)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SoundWave must not be null."));
		return;
	}
	if (!FPaths::GetExtension(FilePath).Equals(TEXT("wav"), ESearchCase::IgnoreCase))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("export_wav requires a \".wav\" output path, got \"%s\"."), *FilePath));
		return;
	}

	const FString Directory = FPaths::GetPath(FilePath);
	if (!Directory.IsEmpty())
	{
		IFileManager::Get().MakeDirectory(*Directory, /*Tree=*/true);
	}

	// ExportToFile resolves the matching UExporter for SoundWave + "wav" itself (SoundExporterWAV
	// for mono/stereo, SoundSurroundExporterWAV for more channels) and builds the export in
	// memory before writing to disk -- no UAssetExportTask ceremony needed from C++.
	const bool bExported = UExporter::ExportToFile(SoundWave, /*Exporter=*/nullptr, *FilePath, /*InSelectedOnly=*/false) != 0;
	if (!bExported || !IFileManager::Get().FileExists(*FilePath))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Failed to export %s to \"%s\"."), *SoundWave->GetPathName(), *FilePath));
	}
}
