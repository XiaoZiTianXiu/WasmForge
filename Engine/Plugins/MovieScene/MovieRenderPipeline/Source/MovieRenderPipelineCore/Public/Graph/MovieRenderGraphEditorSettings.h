// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPath.h"

#include "MovieGraphDataTypes.h"
#include "MovieGraphQuickRenderSettings.h"
#include "MoviePipelinePostRenderSettings.h"

#include "MovieRenderGraphEditorSettings.generated.h"

#define UE_API MOVIERENDERPIPELINECORE_API

/** The default configuration type assigned to newly created jobs in the queue. */
UENUM()
enum class EMoviePipelineDefaultConfigType : uint8
{
	Basic,
	MovieRenderGraph,
	LegacyPreset
};

UCLASS(MinimalAPI, BlueprintType, Config=EditorPerProjectUserSettings, meta=(DisplayName="Movie Render Graph"))
class UMovieRenderGraphEditorSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UE_API UMovieRenderGraphEditorSettings();

	UE_API virtual void PostInitProperties() override;

	UE_API virtual FName GetCategoryName() const override;

#if WITH_EDITOR
	UE_API virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent) override;
#endif

	/** If playing back media post-render, these settings dictate how that will be done. */
	UPROPERTY(Config, EditAnywhere, Category="Play Render Output", meta=(ShowOnlyInnerProperties))
	FMovieGraphPostRenderSettings PostRenderSettings;

	/** The configuration type assigned to newly created jobs within the editor. */
	UPROPERTY(Config, EditAnywhere, Category="Queue Defaults")
	EMoviePipelineDefaultConfigType DefaultConfigType = EMoviePipelineDefaultConfigType::Basic;

	/**
	 * Output types visible as toggle buttons in Basic Config mode.
	 * Each entry is the soft class path of a UMovieGraphFileOutputNode subclass.
	 */
	UPROPERTY(Config)
	TArray<FSoftClassPath> VisibleBasicConfigOutputTypes;

	/** Whether the Burn In Class property is shown in Basic Config mode. */
	UPROPERTY(Config)
	bool bShowBurnInForBasicConfig = false;

	/** Output types visible as toggle buttons in Quick Render Basic Config mode. */
	UPROPERTY(Config)
	TArray<FSoftClassPath> VisibleQuickRenderBasicConfigOutputTypes;

	/** Whether the Burn In Class property is shown in Quick Render Basic Config mode. */
	UPROPERTY(Config)
	bool bShowBurnInForQuickRenderBasicConfig = false;

	/** Whether the Author property is shown in Quick Render settings. */
	UPROPERTY(Config)
	bool bShowQuickRenderAuthor = false;

	/** Whether the Comment property is shown in Quick Render settings. */
	UPROPERTY(Config)
	bool bShowQuickRenderComment = false;

	/** Whether the Output category is shown for Quick Render Basic configuration. */
	UPROPERTY(Config)
	bool bShowQuickRenderBasicConfigOutput = true;

	/** Whether the Rendering category is shown for Quick Render Basic configuration. */
	UPROPERTY(Config)
	bool bShowQuickRenderBasicConfigRendering = false;

private:
	/** Tracks whether PSD support has been added to editor preferences saved before the format was introduced. */
	UPROPERTY(Config)
	bool bHasMigratedPSDOutputTypePriority = false;
};

#undef UE_API
