// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineEditorSettings.h"

FName UAnimGenOfflineEditorSettings::GetContainerName() const
{
	return TEXT("Editor");
}

FName UAnimGenOfflineEditorSettings::GetCategoryName() const
{
	return TEXT("Plugins");
}

FName UAnimGenOfflineEditorSettings::GetSectionName() const
{
	return TEXT("AnimGenOffline");
}

FColor UAnimGenOfflineEditorSettings::GetDefaultSplineColor() const
{
	return DefaultSplineColor;
}

FLinearColor UAnimGenOfflineEditorSettings::GetGeneratedTrajectoryLineColor() const
{
	return GeneratedTrajectoryLineColor;
}

FLinearColor UAnimGenOfflineEditorSettings::GetTargetPoseColor() const
{
	return TargetPoseColor;
}

FLinearColor UAnimGenOfflineEditorSettings::GetEffectorTargetPoseColor() const
{
	return EffectorTargetPoseColor;
}

FLinearColor UAnimGenOfflineEditorSettings::GetEffectorMarkerColor() const
{
	return EffectorMarkerColor;
}

FLinearColor UAnimGenOfflineEditorSettings::GetTargetTransformColor() const
{
	return TargetTransformColor;
}

FLinearColor UAnimGenOfflineEditorSettings::GetTargetSelectionColor() const
{
	return TargetSelectionColor;
}

FLinearColor UAnimGenOfflineEditorSettings::GetRetargetConstraintColor() const
{
	return RetargetConstraintColor;
}

FLinearColor UAnimGenOfflineEditorSettings::GetRetargetGeneratedPoseColor() const
{
	return RetargetGeneratedPoseColor;
}

FLinearColor UAnimGenOfflineEditorSettings::GetRetargetRoundTripColor() const
{
	return RetargetRoundTripColor;
}

bool UAnimGenOfflineEditorSettings::GetRewindAfterGenerate() const
{
	return bAutoRewindAfterGenerate;
}

bool UAnimGenOfflineEditorSettings::GetAutoAdjustPlayRange() const
{
	return bAutoAdjustPlayRange;
}

bool UAnimGenOfflineEditorSettings::GetAutoFocusSequencer() const
{
	return bAutoFocusSequencer;
}

bool UAnimGenOfflineEditorSettings::GetAutoZoomSequencerPlayRange() const
{
	return bAutoZoomSequencerPlayRange;
}

float UAnimGenOfflineEditorSettings::GetGenerationResultsNotificationDuration() const
{
	return GenerationResultsNotificationDuration;
}

bool UAnimGenOfflineEditorSettings::GetCreateSplineForNewCharacter() const
{
	return bCreateSplineForNewCharacter;
}

bool UAnimGenOfflineEditorSettings::GetAddTransformTrackForNewCharacter() const
{
	return bAddTransformTrackForNewCharacter;
}

bool UAnimGenOfflineEditorSettings::GetSetupLayeredControlRigForNewCharacter() const
{
	return bSetupLayeredControlRigForNewCharacter;
}

bool UAnimGenOfflineEditorSettings::GetEnableTargetPoseStamping() const
{
	return bEnableTargetPoseStamping;
}

bool UAnimGenOfflineEditorSettings::IsPosingAllowedInViewMode() const
{
	return bAllowPosingInViewMode;
}

void UAnimGenOfflineEditorSettings::SetEnableTargetPoseStamping(bool bEnabled)
{
	bEnableTargetPoseStamping = bEnabled;
}

const FAnimGenOfflineCharacterSettings& UAnimGenOfflineEditorUserState::GetLastCharacterSettings() const
{
	return LastCharacterSettings;
}

void UAnimGenOfflineEditorUserState::SetLastCharacterSettings(const FAnimGenOfflineCharacterSettings& Settings, FName FavoriteId)
{
	LastCharacterSettings = Settings;
	LastCharacterFavoriteId = FavoriteId;
}

FName UAnimGenOfflineEditorUserState::GetLastCharacterFavoriteId() const
{
	return LastCharacterFavoriteId;
}

EAnimGenOfflineCharacterSourceMode UAnimGenOfflineEditorUserState::GetCharacterSourceMode() const
{
	return CharacterSourceMode;
}

void UAnimGenOfflineEditorUserState::SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode SourceMode)
{
	CharacterSourceMode = SourceMode;
}

bool UAnimGenOfflineEditorUserState::ShouldHideIncompleteCharacterFavorites() const
{
	return bHideIncompleteCharacterFavorites;
}

void UAnimGenOfflineEditorUserState::SetHideIncompleteCharacterFavorites(bool bHide)
{
	bHideIncompleteCharacterFavorites = bHide;
}

EAnimGenOfflineCharacterFavoriteSortMode UAnimGenOfflineEditorUserState::GetCharacterFavoriteSortMode() const
{
	return CharacterFavoriteSortMode;
}

void UAnimGenOfflineEditorUserState::SetCharacterFavoriteSortMode(EAnimGenOfflineCharacterFavoriteSortMode SortMode)
{
	CharacterFavoriteSortMode = SortMode;
}

bool UAnimGenOfflineEditorUserState::IsLiveUpdateEnabled() const
{
	return bLiveUpdateEnabled;
}

void UAnimGenOfflineEditorUserState::SetLiveUpdateEnabled(bool bEnabled)
{
	if (bLiveUpdateEnabled == bEnabled)
	{
		return;
	}

	bLiveUpdateEnabled = bEnabled;
	SaveConfig();
}

bool UAnimGenOfflineEditorUserState::IsDrawingEnabled() const
{
	return bDrawingEnabled;
}

void UAnimGenOfflineEditorUserState::SetDrawingEnabled(bool bEnabled)
{
	if (bDrawingEnabled == bEnabled)
	{
		return;
	}

	bDrawingEnabled = bEnabled;
	SaveConfig();
}

bool UAnimGenOfflineEditorUserState::ShouldDrawFootContacts() const
{
	return bDrawingEnabled && bDrawFootContacts;
}

bool UAnimGenOfflineEditorUserState::ShouldDrawTargetPoses() const
{
	return bDrawingEnabled && bDrawTargetPoses;
}

bool UAnimGenOfflineEditorUserState::ShouldDrawTargetTransforms() const
{
	return bDrawingEnabled && bDrawTargetTransforms;
}

bool UAnimGenOfflineEditorUserState::ShouldDrawGeneratedTrajectory() const
{
	return bDrawingEnabled && bDrawGeneratedTrajectory;
}

bool UAnimGenOfflineEditorUserState::ShouldDrawAllSections() const
{
	return bDrawAllSections;
}

FName UAnimGenOfflineEditorUserState::GetDrawFootContactsPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UAnimGenOfflineEditorUserState, bDrawFootContacts);
}

FName UAnimGenOfflineEditorUserState::GetDrawTargetPosesPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UAnimGenOfflineEditorUserState, bDrawTargetPoses);
}

FName UAnimGenOfflineEditorUserState::GetDrawTargetTransformsPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UAnimGenOfflineEditorUserState, bDrawTargetTransforms);
}

FName UAnimGenOfflineEditorUserState::GetDrawGeneratedTrajectoryPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UAnimGenOfflineEditorUserState, bDrawGeneratedTrajectory);
}

FName UAnimGenOfflineEditorUserState::GetDrawAllSectionsPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UAnimGenOfflineEditorUserState, bDrawAllSections);
}

