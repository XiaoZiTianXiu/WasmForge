// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MoviePipelineBasicConfig.h"
#include "MovieRenderPipelineDataTypes.h"

#include "MovieGraphQuickRenderSettings.generated.h"

#define UE_API MOVIERENDERPIPELINECORE_API

class UMovieGraphConfig;
class UMovieJobVariableAssignmentContainer;

/** The type of render that the Quick Render toolbar button performs. */
UENUM(BlueprintType)
enum class EMovieGraphQuickRenderButtonMode : uint8
{
	/** Uses the active queue in the Movie Render Queue editor to do a render. */
	NormalMovieRenderQueue,

	/** Use the Quick Render configuration to do a render. */
	QuickRender
};

/** The world used to render a Quick Render. Independent of camera and frame range selection. */
UENUM(BlueprintType)
enum class EMovieGraphQuickRenderExecutionMode : uint8
{
	PlayInEditor UMETA(DisplayName = "Play In Editor (PIE)"),
	EditorWorld UMETA(DisplayName = "Editor World (no PIE)")
};

/** The available modes for Quick Render to be put into. */
UENUM(BlueprintType)
enum class EMovieGraphQuickRenderMode : uint8
{
	/** Renders the level sequence that is currently active in Sequencer. */
	CurrentSequence,

	/** Renders the level sequence active in Sequencer, but uses the viewport's camera instead (for the entire duration of the render). */
	UseViewportCameraInSequence,

	/** Renders a single frame using the current viewport's camera. */
	CurrentViewport UMETA(DisplayName="Current Viewport (Still)"),

	/** Renders one frame for each camera actor selected in the Outliner. */
	SelectedCameras UMETA(DisplayName="Selected Cameras (Still)"),

	/** Renders the shot that Sequencer's playhead is currently at. This mode is currently not implemented. */
	/* CurrentShotAtPlayhead, */
};

/** The frame range within the active level sequence that a Quick Render should use. */
UENUM(BlueprintType)
enum class EMovieGraphQuickRenderFrameRangeType : uint8
{
	/** Use the frame range specified by the sequence's start and end frame. */
	PlaybackRange,

	/** Use the sequence's selection as the start and end frame. */
	SelectionRange,

	/** Use a custom frame range. */
	Custom
};

/** The available configuration types for Quick Render. */
UENUM(BlueprintType)
enum class EMovieGraphQuickRenderConfigurationType : uint8
{
	/** Use Basic configuration. */
	Basic,

	/** Use a Movie Render Graph configuration. */
	Graph
};

UE_DEPRECATED(5.8, "Use EMoviePipelinePostRenderActionType instead")
typedef EMoviePipelinePostRenderActionType EMovieGraphQuickRenderPostRenderActionType;

/** The aspects of the viewport that should be applied to the quick render. */
UENUM(BlueprintType, Flags, meta = (Bitflags, UseEnumValuesAsMaskValuesInEditor = "true"))
enum class EMovieGraphQuickRenderViewportLookFlags : uint8
{
	None		= 0	UMETA(Hidden),
	Ocio		= 1 << 0 UMETA(DisplayName = "OCIO"),
	ShowFlags	= 1 << 1,
	ViewMode	= 1 << 2,
	Visibility	= 1 << 3,
	EditorOnlyActors = 1 << 4 UMETA(DisplayName = "Show Editor-Only Actors")
};
ENUM_CLASS_FLAGS(EMovieGraphQuickRenderViewportLookFlags)

#if WITH_EDITOR
DECLARE_MULTICAST_DELEGATE(FOnMovieGraphQuickRenderGraphChanged);
#endif

/** Data that specifies user-configurable aspects of a quick render. Settings are stored for each mode separately. */
UCLASS(MinimalAPI, BlueprintType)
class UMovieGraphQuickRenderSettings : public UObject
{
	GENERATED_BODY()

public:
	UMovieGraphQuickRenderSettings() = default;
	
	/** Gets the Quick Render settings (for a specific mode) that have been persisted to disk (Saved/MovieRenderPipeline/QuickRenderSettings.uasset). */
	UFUNCTION(BlueprintCallable, Category="Quick Render")
	static UE_API UMovieGraphQuickRenderModeSettings* GetSavedQuickRenderModeSettings(EMovieGraphQuickRenderMode SettingsMode);

private:
	inline static const FString QuickRenderSettingsPackagePath = TEXT("/Temp/MovieRenderPipeline/QuickRenderSettings");
	inline static FDelegateHandle OnEnginePreExitHandle;

	/**
	 * Individual settings for each mode. Some modes have shared settings, hence why this is keyed by FName (an internal identifier) instead of
	 * the mode enum.
	 */
	UPROPERTY()
	TMap<FName, TObjectPtr<UMovieGraphQuickRenderModeSettings>> ModeSettings;

private:
#if WITH_EDITOR
	/** Saves the settings to a uasset file (Saved/MovieRenderPipeline/QuickRenderSettings.uasset). The file will be created if it doesn't exist. */
	static void SaveSettings(const UMovieGraphQuickRenderSettings* InSettings);

	// Individual mode settings objects need to notify this parent settings container that it should save.
	friend class UMovieGraphQuickRenderModeSettings;
	void NotifyNeedsSave();
#endif	// WITH_EDITOR
};

/** Settings for a specific mode within Quick Render. Note that some modes share settings. */
UCLASS(MinimalAPI, BlueprintType)
class UMovieGraphQuickRenderModeSettings : public UObject
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphQuickRenderModeSettings();

	/**
	 * Within the settings object provided, refreshes the variable assignments in the settings to match the setting's GraphPreset. Note that
	 * changing the graph preset within the editor will do this automatically, but if changing the graph outside of the editor, this may need to be
	 * run manually.
	 */
	UFUNCTION(BlueprintCallable, Category="Quick Render")
	static UE_API void RefreshVariableAssignments(UMovieGraphQuickRenderModeSettings* InSettings);

	/**
	 * Gets the Basic configuration used when the configuration type is Basic (creating it if it does not exist yet), or nullptr when using Graph
	 * configuration.
	 */
	UFUNCTION(BlueprintCallable, Category="Quick Render")
	UE_API UMoviePipelineBasicConfig* GetBasicConfig();
	UE_API const UMoviePipelineBasicConfig* GetBasicConfig() const;

	/** Gets which configuration type Quick Render is using. */
	UFUNCTION(BlueprintPure, Category="Quick Render")
	UE_API EMovieGraphQuickRenderConfigurationType GetConfigurationType() const;

	/** Sets which configuration type Quick Render should use. */
	UFUNCTION(BlueprintCallable, Category="Quick Render")
	UE_API void SetConfigurationType(EMovieGraphQuickRenderConfigurationType InConfigurationType);

	/**
	 * Gets the variable assignments for the specified graph asset. Note that there will normally only be one variable assignment container for these
	 * quick render settings (the assignments for the graph specified in `GraphPreset`). However, `GraphPreset` may have subgraphs, and subgraphs
	 * store their variable assignments in separate containers. If you need to update the variable assignments for those subgraph(s), this method
	 * provides a convenient way of getting their assignments (instead of iterating through `GraphVariableAssignments`).
	 */
	UFUNCTION(BlueprintCallable, Category="Quick Render")
	UE_API UMovieJobVariableAssignmentContainer* GetVariableAssignmentsForGraph(const TSoftObjectPtr<UMovieGraphConfig>& InGraphConfigPath) const;

#if WITH_EDITOR
	FOnMovieGraphQuickRenderGraphChanged OnGraphChangedDelegate;
#endif
	
	/** Editor World renders the loaded editor world without gameplay, physics, or sequence events. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quick Render", DisplayName = "Render Mode")
	EMovieGraphQuickRenderExecutionMode ExecutionMode = EMovieGraphQuickRenderExecutionMode::PlayInEditor;

	/** The graph preset that is used to configure the render if ConfigurationType is Graph. If not specified, the quick render default graph will be used. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Configuration", DisplayName="Movie Render Graph Config")
	TSoftObjectPtr<UMovieGraphConfig> GraphPreset;

	/** (Optional) If left blank, will default to system username. Can be shown in burn in as a first point of contact about the content. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Configuration")
	FString Author;

	/** (Optional) If specified, will be shown in the burn in to allow users to keep track of notes about a render. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Configuration", meta=(MultiLine=true))
	FString Comment;
	
	/**
	 * If this override is set, this sequence will be used instead of the level sequence that's active in Sequencer. In UI-based Quick Render, this
	 * property is never set directly because Sequencer is always used. However, for scripting purposes, there may be cases where Sequencer is not
	 * open, and a specific level sequence needs to be used.
	 */
	UPROPERTY(BlueprintReadWrite, Category="Configuration")
	TSoftObjectPtr<class ULevelSequence> LevelSequenceOverride = nullptr;

	/** The action that quick render should perform after a render is finished. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Configuration", DisplayName="After Render")
	EMoviePipelinePostRenderActionType PostRenderBehavior = EMoviePipelinePostRenderActionType::PlayRenderOutput;

	/** Deprecated. Apply Viewport Look is now controlled directly by ViewportLookFlags. */
	UE_DEPRECATED(5.9, "Apply Viewport Look is now controlled directly by ViewportLookFlags.")
	UPROPERTY(BlueprintReadWrite, Category="Quick Render", meta=(DeprecatedProperty, DeprecationMessage="Apply Viewport Look is now controlled directly by ViewportLookFlags."))
	bool bOverride_ViewportLookFlags = true;

	// Note: ViewportLookFlags is an int32 instead of the enum to satisfy the requirement of the Bitmask/BitmaskEnum metadata; this can be changed back to the enum once
	// a proper customization per the design is done.
	
	/** The properties of the viewport that should be applied to the quick render. These will override any equivalent properties specified in the graph. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Quick Render", DisplayName="Apply Viewport Look", meta=(Bitmask, BitmaskEnum="/Script/MovieRenderPipelineCore.EMovieGraphQuickRenderViewportLookFlags"))
	int32 ViewportLookFlags = static_cast<int32>(EMovieGraphQuickRenderViewportLookFlags::None);

	/** The frame range that should be used to render from. Not applicable to modes that only render stills. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Quick Render", DisplayName="Sequencer Frame Range")
	EMovieGraphQuickRenderFrameRangeType FrameRangeType = EMovieGraphQuickRenderFrameRangeType::PlaybackRange;

	/** Enables/disables the CustomStartFrame property from taking effect. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Quick Render", meta=(InlineEditConditionToggle))
	bool bOverride_CustomStartFrame = false;

	/** The frame in the level sequence that the render will begin on. This frame number is inclusive, meaning that this frame will be included in the rendered frames. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Quick Render", meta=(EditCondition="bOverride_CustomStartFrame"))
	int32 CustomStartFrame = 0;

	/** Enables/disables the CustomEndFrame property from taking effect. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Quick Render", meta=(InlineEditConditionToggle))
	bool bOverride_CustomEndFrame = false;

	/** The frame in the level sequence that the render will end on. This frame number is exclusive, meaning that the rendered frames will include the frames up until (but excluding) this frame. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Quick Render", meta=(EditCondition="bOverride_CustomEndFrame"))
	int32 CustomEndFrame = 0;

	/** Values that are set on the variables contained within the graph preset. See note on RefreshVariableAssignments(). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Primary Graph Variables")
	TArray<TObjectPtr<UMovieJobVariableAssignmentContainer>> GraphVariableAssignments;

private:
	/** The configuration type that is used to configure the render. Use SetConfigurationType() to change it. */
	UPROPERTY()
	EMovieGraphQuickRenderConfigurationType ConfigurationType = EMovieGraphQuickRenderConfigurationType::Basic;

	/** Ensures the Basic configuration used when ConfigurationType is Basic exists. */
	UMoviePipelineBasicConfig* SetupBasicConfiguration(bool bShouldModify = true);

	/** The Basic configuration that is used to configure the render if ConfigurationType is Basic. */
	UPROPERTY(Instanced)
	TObjectPtr<UMoviePipelineBasicConfig> BasicConfig;

	friend class UMovieGraphQuickRenderSettings;

private:
	//~ Begin UObject Interface
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostLoad() override;
	//~ End UObject Interface

#if WITH_EDITOR
	/** Lets the parent settings object know that these settings should be saved. */
	void NotifyNeedsSave();

	//~ Begin UObject Interface
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostTransacted(const FTransactionObjectEvent& TransactionEvent) override;
	//~ End UObject Interface
#endif
};

#undef UE_API
