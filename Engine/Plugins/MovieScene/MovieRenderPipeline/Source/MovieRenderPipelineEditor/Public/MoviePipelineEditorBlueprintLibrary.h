// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "UObject/ObjectMacros.h"
#include "UObject/TextProperty.h"
#include "Internationalization/Text.h"
#include "Containers/UnrealString.h"
#include "Templates/SubclassOf.h"
#include "MoviePipelinePrimaryConfig.h"

#include "MoviePipelineEditorBlueprintLibrary.generated.h"

#define UE_API MOVIERENDERPIPELINEEDITOR_API

// Forward Declare
class UMovieGraphConfig;
class UMoviePipelinePrimaryConfig;
class UMoviePipelineExecutorJob;
class ULevelSequence;

UCLASS(MinimalAPI, meta=(ScriptName="MoviePipelineEditorLibrary"))
class UMoviePipelineEditorBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
	
public:
	/**
	 * Duplicates InConfig into a new asset named InFileName.
	 *
	 * InPackagePath is treated as an asset path, so the asset is created in its parent folder: "/Game/Presets/MyAsset"
	 * creates "/Game/Presets/<InFileName>". To create the asset inside a folder, pass the folder with a trailing slash
	 * (eg, "/Game/Presets/").
	 *
	 * If bInSaveAsset is true, the package is saved without any prompt, and is checked out or marked for add in source
	 * control if it is enabled. Returns false if InConfig is null, the package name is invalid (OutErrorReason describes
	 * why), or the save fails.
	 */
	UFUNCTION(BlueprintCallable, Category = "Movie Render Pipeline")
	static UE_API bool ExportConfigToAsset(const UMoviePipelinePrimaryConfig* InConfig, const FString& InPackagePath, const FString& InFileName, const bool bInSaveAsset, UMoviePipelinePrimaryConfig*& OutAsset, FText& OutErrorReason);

	/** Checks to see if any of the Jobs try to point to maps that wouldn't be valid on a remote render (ie: unsaved maps) */
	UFUNCTION(BlueprintPure, Category = "Movie Render Pipeline")
	static UE_API bool IsMapValidForRemoteRender(const TArray<UMoviePipelineExecutorJob*>& InJobs);

	/** Pop a dialog box that specifies that they cannot render due to never saved map. Only shows OK button. */
	UFUNCTION(BlueprintCallable, Category = "Movie Render Pipeline")
	static UE_API void WarnUserOfUnsavedMap();

	/** Take the specified Queue, duplicate it and write it to disk in the ../Saved/MovieRenderPipeline/ folder. Returns the duplicated queue. */
	UFUNCTION(BlueprintCallable, Category = "Movie Render Pipeline")
	static UE_API UMoviePipelineQueue* SaveQueueToManifestFile(UMoviePipelineQueue* InPipelineQueue, FString& OutManifestFilePath);

	/** Loads the specified manifest file and converts it into an FString to be embedded with HTTP REST requests. Use in combination with SaveQueueToManifestFile. */
	UFUNCTION(BlueprintCallable, Category = "Movie Render Pipeline")
	static UE_API FString ConvertManifestFileToString(const FString& InManifestFilePath);

	/**
	 * Create a job from a level sequence. Sets the map as the current editor world, the author, the sequence and the job name as the sequence name on the new job. Returns the newly created job.
	 *
	 * The job is created in Preset mode with an empty configuration; the user's default configuration type is not applied.
	 * Call ApplyDefaultConfigurationTypeToJob() on the returned job to match the job created by the Movie Render Queue UI.
	 */
	UFUNCTION(BlueprintCallable, Category = "Movie Render Pipeline")
	static UE_API UMoviePipelineExecutorJob* CreateJobFromSequence(UMoviePipelineQueue* InPipelineQueue, const ULevelSequence* InSequence);

	/**
	 * Applies the user's default configuration type (Basic, Movie Render Graph, or legacy Preset) to the given job. The
	 * default comes from the per-user Movie Render Graph editor settings (UMovieRenderGraphEditorSettings::DefaultConfigType).
	 */
	UFUNCTION(BlueprintCallable, Category = "Movie Render Pipeline")
	static UE_API void ApplyDefaultConfigurationTypeToJob(UMoviePipelineExecutorJob* InJob);

	/** Assigns the project's default graph configuration to the given job, and switches it to graph configuration mode. */
	UFUNCTION(BlueprintCallable, Category = "Movie Render Pipeline", meta = (AdvancedDisplay="bCreateTransaction"))
	static UE_API void AssignDefaultGraphPresetToJob(UMoviePipelineExecutorJob* InJob, const bool bCreateTransaction = true);

	/**
	 * Ensure the job has the settings specified by the project settings added. Idempotent per-job:
	 * once defaults have been applied, subsequent calls are no-ops so that settings the user has
	 * deliberately removed won't be resurrected. Pass bForce=true to re-apply after an explicit
	 * configuration reset (e.g. SetConfiguration to a fresh empty config).
	 */
	UFUNCTION(BlueprintCallable, Category = "Movie Render Pipeline")
	static UE_API void EnsureJobHasDefaultSettings(UMoviePipelineExecutorJob* InJob, bool bForce = false);

	/** Returns display string for output directory for this job. Does not resolve the full path from tokens. */
	UFUNCTION(BlueprintCallable, Category = "Movie Render Pipeline")
	static UE_API bool GetDisplayOutputPathFromJob(UMoviePipelineExecutorJob* InJob, FString& OutOutputPath);

	/**
	 * Resolves as much of the output directory for this job into a usable directory path as possible. Cannot
	 * resolve anything that relies on shot name, frame numbers, etc. Returns an empty string upon failure.
	 * @see TryResolveOutputDirectoryFromJob() for the same function which also provides the failure reason
	 */
	UFUNCTION(BlueprintCallable, Category = "Movie Render Pipeline")
	static UE_API FString ResolveOutputDirectoryFromJob(UMoviePipelineExecutorJob* InJob);

	/**
	 * The same as ResolveOutputDirectoryFromJob: returns the resolved output directory, but reports an error string via
	 * OutError if resolution failed (e.g. graph traversal could not be completed). Returns an empty string on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "Movie Render Pipeline")
	static UE_API FString TryResolveOutputDirectoryFromJob(UMoviePipelineExecutorJob* InJob, FText& OutError);

	/**
	 * Generates a UMovieGraphConfig from the job's Basic config.
	 * Prompts the user to choose a save location via a Save Asset dialog, saves the asset to disk, then switches the
	 * job to Graph configuration mode using the newly saved asset.
	 *
	 * @param InJob  The job to convert. Must be using Basic configuration mode.
	 * @return true if the graph was saved and the job was switched; false if the job is not in Basic mode,
	 *         graph generation or asset creation failed, the user canceled, or the save failed.
	 */
	UFUNCTION(BlueprintCallable, Category = "Movie Render Pipeline")
	static UE_API bool SaveBasicConfigAsGraphConfig(UMoviePipelineExecutorJob* InJob);

	/**
	 * Generates a UMovieGraphConfig from the job's Basic config and saves it to the given asset path without showing any UI.
	 * Raises a script error if the job is not in Basic mode, the path is invalid or occupied, or the save fails.
	 *
	 * @param InJob                 The job to convert. Must be using Basic configuration mode.
	 * @param InAssetPath           Destination long package name (e.g. /Game/Cinematics/MyGraph) or matching top-level object path (e.g. /Game/Cinematics/MyGraph.MyGraph).
	 * @param bInSwitchJobToGraph   If true, switch the job to Graph configuration mode using the saved asset.
	 * @param bInOverwriteExisting  If true, replace an existing Movie Render Graph config at that path; assets of any other type are never replaced. Otherwise any existing asset there is an error.
	 * @return The saved graph asset, or nullptr if an error was raised.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API UMovieGraphConfig* SaveBasicConfigAsGraphConfigToAsset(UMoviePipelineExecutorJob* InJob, const FString& InAssetPath, const bool bInSwitchJobToGraph = true, const bool bInOverwriteExisting = false);

	/**
	 * Saves the current values of a Movie Render Pipeline settings class (its class default object) to config, the same
	 * way Project Settings and Editor Preferences do. Changes made to settings from script otherwise only last for the
	 * current editor session.
	 *
	 * Project-wide settings (eg, MovieRenderPipelineProjectSettings, MovieGraphProjectSettings) are written to the
	 * project's Default*.ini for the class, which must be writable (checked out); no source control prompt is shown.
	 * Per-user settings (eg, MovieRenderGraphEditorSettings) are written to the user's config.
	 *
	 * Raises a script error if the class isn't a config class from the Movie Render Pipeline plugin, or if its
	 * Default*.ini is read-only.
	 *
	 * @param InSettingsClass  The settings class to save (eg, MovieRenderPipelineProjectSettings).
	 * @return True if the settings were saved; false if an error was raised.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API bool SaveSettings(TSubclassOf<UObject> InSettingsClass);
};

#undef UE_API
