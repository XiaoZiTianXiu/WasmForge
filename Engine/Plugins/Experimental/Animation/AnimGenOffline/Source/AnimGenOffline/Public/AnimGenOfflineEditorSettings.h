// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimGenOfflineCharacterFavorite.h"
#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPath.h"
#include "AnimGenOfflineEditorSettings.generated.h"

#define UE_API ANIMGENOFFLINE_API

UENUM()
enum class EAnimGenOfflineCharacterFavoriteSortMode : uint8
{
	Name,
	PoseGenerator,
	MostRecentlyUsed
};

UENUM()
enum class EAnimGenOfflineCharacterSourceMode : uint8
{
	SkeletalMesh,
	Blueprint,
	LevelActor
};

// The global settings for the AnimGenOffline framework.
UCLASS(Config=EditorPerProjectUserSettings, DefaultConfig, meta=(DisplayName="AnimGenOffline"))
class UE_API UAnimGenOfflineEditorSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	//~ Begin UDeveloperSettings overrides.
	virtual FName GetContainerName() const override;
	virtual FName GetCategoryName() const override;
	virtual FName GetSectionName() const override;
	//~ End UDeveloperSettings overrides.

	FColor GetDefaultSplineColor() const;
	FLinearColor GetGeneratedTrajectoryLineColor() const;
	FLinearColor GetTargetPoseColor() const;
	FLinearColor GetEffectorTargetPoseColor() const;
	FLinearColor GetEffectorMarkerColor() const;
	FLinearColor GetTargetTransformColor() const;
	FLinearColor GetTargetSelectionColor() const;
	FLinearColor GetRetargetConstraintColor() const;
	FLinearColor GetRetargetGeneratedPoseColor() const;
	FLinearColor GetRetargetRoundTripColor() const;
	bool GetRewindAfterGenerate() const;
	bool GetAutoAdjustPlayRange() const;
	bool GetAutoFocusSequencer() const;
	bool GetAutoZoomSequencerPlayRange() const;
	float GetGenerationResultsNotificationDuration() const;
	bool GetCreateSplineForNewCharacter() const;
	bool GetAddTransformTrackForNewCharacter() const;
	bool GetSetupLayeredControlRigForNewCharacter() const;
	bool GetEnableTargetPoseStamping() const;

	// View mode posing requires a backward solve preview of the generated animation.
	bool IsPosingAllowedInViewMode() const;

	// Toggles the Enable Target Pose Stamping setting for the running session, without writing the project defaults.
	void SetEnableTargetPoseStamping(bool bEnabled);

private:
	// The default color of the spline when creating a spline through some helper functions.
	UPROPERTY(Config, EditAnywhere, Category="")
	FColor DefaultSplineColor = FColor::Cyan;

	// The color of the generated trajectory line, drawn through the per-frame actor positions when a
	// generation derives the trajectory from its own root motion instead of following the Sequencer one.
	UPROPERTY(Config, EditAnywhere, Category="Viewport Colors")
	FLinearColor GeneratedTrajectoryLineColor = FLinearColor::Black;

	// The color of the captured target-pose ghost skeletons that constrain the full body.
	UPROPERTY(Config, EditAnywhere, Category="Viewport Colors")
	FLinearColor TargetPoseColor = FLinearColor(0.65f, 0.65f, 0.65f);

	// The color of the captured pose ghosts that only provide context around keyed effectors.
	UPROPERTY(Config, EditAnywhere, Category="Viewport Colors")
	FLinearColor EffectorTargetPoseColor = FLinearColor(0.4f, 0.4f, 0.4f);

	// The color of the marker spheres drawn on the constrained effector bones of a target pose.
	UPROPERTY(Config, EditAnywhere, Category="Viewport Colors")
	FLinearColor EffectorMarkerColor = FLinearColor(1.0f, 0.05f, 0.05f);

	// The color of the target-transform markers and the dashed path that links all targets in time order.
	UPROPERTY(Config, EditAnywhere, Category="Viewport Colors")
	FLinearColor TargetTransformColor = FLinearColor(0.0f, 0.6f, 1.0f);

	// The color of the selected target-transform marker and of the target pose being edited.
	UPROPERTY(Config, EditAnywhere, Category="Viewport Colors")
	FLinearColor TargetSelectionColor = FLinearColor(1.0f, 0.75f, 0.1f);

	// Retarget debug overlay color of the constraints as the model received them, on the generation skeleton.
	UPROPERTY(Config, EditAnywhere, Category="Viewport Colors")
	FLinearColor RetargetConstraintColor = FLinearColor(1.0f, 0.45f, 0.0f);

	// Retarget debug overlay color of the pose the model produced, before the retarget onto the character.
	UPROPERTY(Config, EditAnywhere, Category="Viewport Colors")
	FLinearColor RetargetGeneratedPoseColor = FLinearColor(1.0f, 0.15f, 0.15f);

	// Retarget debug overlay color of the constraints carried back onto the character, the round trip.
	UPROPERTY(Config, EditAnywhere, Category="Viewport Colors")
	FLinearColor RetargetRoundTripColor = FLinearColor(0.6f, 0.3f, 1.0f);

	// Automatically rewind sequencer to the start of the section that has been generated?
	UPROPERTY(Config, EditAnywhere, Category="")
	bool bAutoRewindAfterGenerate = false;

	// Automatically adjust the sequencer play range after generating?
	UPROPERTY(Config, EditAnywhere, Category="")
	bool bAutoAdjustPlayRange = false;

	// Automatically focus on the sequencer window after generating? This allows you to directly press space bar to play.
	UPROPERTY(Config, EditAnywhere, Category="")
	bool bAutoFocusSequencer = false;

	// Automatically zoom to fit the sequencer play range after generate?
	UPROPERTY(Config, EditAnywhere, Category="")
	bool bAutoZoomSequencerPlayRange = false;

	// How long the animation generation results notification stays on screen before it fades out, in seconds.
	UPROPERTY(Config, EditAnywhere, Category="", meta=(ClampMin="1.0", UIMin="1.0", UIMax="60.0", Units="s"))
	float GenerationResultsNotificationDuration = 5.0f;

	// Add a spline actor and attach the character to it, so it follows the spline?
	UPROPERTY(Config, EditAnywhere, Category="Add Character Defaults")
	bool bCreateSplineForNewCharacter = AnimGenOffline::bDefaultCreateSplineForNewCharacter;

	// Add a transform track to the character?
	UPROPERTY(Config, EditAnywhere, Category="Add Character Defaults")
	bool bAddTransformTrackForNewCharacter = AnimGenOffline::bDefaultAddTransformTrackForNewCharacter;

	// Add a persistent Control Rig track to the character to author target poses separately from the
	// generated animation? Only generators that support target poses feed those poses back into generation.
	UPROPERTY(Config, EditAnywhere, Category="Add Character Defaults", meta=(DisplayName="Set Up Control Rig for New Character"))
	bool bSetupLayeredControlRigForNewCharacter = AnimGenOffline::bDefaultSetupLayeredControlRigForNewCharacter;

	// When keying a target pose, also key the Control Rig at the previous and the next target
	// pose frames, pinning those poses so the newly keyed pose cannot bleed into them.
	UPROPERTY(Config, EditAnywhere, Category="", meta=(DisplayName="Enable Target Pose Stamping"))
	bool bEnableTargetPoseStamping = false;

	// Disabling this keeps the Control Rig inactive in view mode. The keyframe button can still capture target poses.
	UPROPERTY(Config, EditAnywhere, Category="", meta=(DisplayName="Allow Posing in View Mode"))
	bool bAllowPosingInViewMode = false;
};

// Per-user editor state for the AnimGenOffline framework, split from the DefaultConfig settings
// above so dialog choices persist in the user's config rather than the shared project defaults.
UCLASS(Config=EditorPerProjectUserSettings)
class UE_API UAnimGenOfflineEditorUserState : public UObject
{
	GENERATED_BODY()

public:
	// The last accepted settings retain favorite provenance for reconstructing configured character templates.
	const FAnimGenOfflineCharacterSettings& GetLastCharacterSettings() const;
	void SetLastCharacterSettings(const FAnimGenOfflineCharacterSettings& Settings, FName FavoriteId = NAME_None);
	FName GetLastCharacterFavoriteId() const;
	EAnimGenOfflineCharacterSourceMode GetCharacterSourceMode() const;
	void SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode SourceMode);
	bool ShouldHideIncompleteCharacterFavorites() const;
	void SetHideIncompleteCharacterFavorites(bool bHide);
	EAnimGenOfflineCharacterFavoriteSortMode GetCharacterFavoriteSortMode() const;
	void SetCharacterFavoriteSortMode(EAnimGenOfflineCharacterFavoriteSortMode SortMode);

	bool IsLiveUpdateEnabled() const;
	void SetLiveUpdateEnabled(bool bEnabled);

	// Effective draw queries honor this switch without changing the individual checkbox settings.
	bool IsDrawingEnabled() const;
	void SetDrawingEnabled(bool bEnabled);

	bool ShouldDrawFootContacts() const;
	bool ShouldDrawTargetPoses() const;
	bool ShouldDrawTargetTransforms() const;
	bool ShouldDrawGeneratedTrajectory() const;
	bool ShouldDrawAllSections() const;

	// Property names for the global-setting registrations (see FAnimGenOfflineRegistry), exposed
	// here because GET_MEMBER_NAME_CHECKED needs access to the private members.
	static FName GetDrawFootContactsPropertyName();
	static FName GetDrawTargetPosesPropertyName();
	static FName GetDrawTargetTransformsPropertyName();
	static FName GetDrawGeneratedTrajectoryPropertyName();
	static FName GetDrawAllSectionsPropertyName();

private:
	UPROPERTY(Config)
	bool bLiveUpdateEnabled = false;

	UPROPERTY(Config)
	bool bDrawingEnabled = true;

	// Draw the planted foot-contact markers of the last generation. Overrides the per-section
	// Show Foot Contacts toggle while off, like Live Updates overrides Allow Auto Generate On Change.
	UPROPERTY(Config, meta=(DisplayName="Draw Footsteps"))
	bool bDrawFootContacts = true;

	// Draw the captured target-pose ghosts, including the retarget debug overlay of sections that enable it.
	UPROPERTY(Config, meta=(DisplayName="Draw Target Poses"))
	bool bDrawTargetPoses = true;

	// Draw the target-transform markers. While off the markers cannot be selected or dragged either.
	UPROPERTY(Config, meta=(DisplayName="Draw Target Transforms"))
	bool bDrawTargetTransforms = true;

	// Draw the travel path of the last generation as a line through the per-frame actor positions.
	// Only sections that derived the trajectory from their own generated motion draw it.
	UPROPERTY(Config, meta=(DisplayName="Draw Generated Trajectory"))
	bool bDrawGeneratedTrajectory = true;

	// Draw the debug visuals of every generator section in the open sequence. While off, only sections
	// in the Sequencer selection draw, including all sections of a selected track or channel row.
	UPROPERTY(Config, meta=(DisplayName="Draw All Sections"))
	bool bDrawAllSections = true;

	UPROPERTY(Config)
	FAnimGenOfflineCharacterSettings LastCharacterSettings;

	UPROPERTY(Config)
	FName LastCharacterFavoriteId;

	UPROPERTY(Config)
	EAnimGenOfflineCharacterSourceMode CharacterSourceMode = EAnimGenOfflineCharacterSourceMode::SkeletalMesh;

	UPROPERTY(Config)
	bool bHideIncompleteCharacterFavorites = false;

	UPROPERTY(Config)
	EAnimGenOfflineCharacterFavoriteSortMode CharacterFavoriteSortMode = EAnimGenOfflineCharacterFavoriteSortMode::Name;

};

#undef UE_API
