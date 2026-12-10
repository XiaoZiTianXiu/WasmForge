// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimGenOfflineComponentLocator.h"
#include "MovieSceneObjectBindingID.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/ObjectMacros.h"
#include "MovieSceneNameableTrack.h"
#include "Misc/FrameTime.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "AnimGenOfflineGeneratorTrack.generated.h"

class UMovieScene3DTransformTrack;
enum class EAnimGenOfflineEffector : uint8;

#define UE_API ANIMGENOFFLINERUNTIME_API

UCLASS(MinimalAPI)
class UAnimGenOfflineGeneratorTrack : public UMovieSceneNameableTrack
{
	GENERATED_BODY()

public:
	explicit UAnimGenOfflineGeneratorTrack(const FObjectInitializer& ObjectInitializer);

public:
	virtual void PostLoad() override;

	//~ Begin UMovieSceneTrack overrides.
	virtual bool HasSection(const UMovieSceneSection& Section) const override;
	virtual void AddSection(UMovieSceneSection& Section) override;
	virtual void RemoveSection(UMovieSceneSection& Section) override;
	virtual void RemoveSectionAt(int32 SectionIndex) override;
	virtual bool IsEmpty() const override;
	virtual bool SupportsType(TSubclassOf<UMovieSceneSection> SectionClass) const override;
	virtual bool SupportsMultipleRows() const override;
	virtual const TArray<UMovieSceneSection*>& GetAllSections() const override;
	virtual UMovieSceneSection* CreateNewSection() override;
#if WITH_EDITORONLY_DATA
	virtual FText GetDefaultDisplayName() const override;
#endif
	//~ End UMovieSceneTrack overrides.

	UE_API FMovieSceneObjectBindingID ResolveMainMeshBinding() const;
	UE_API UMovieSceneSection* AddNewSectionOnRow(FFrameNumber KeyTime, int32 RowIndex);
	UE_API bool ShouldAutoKeyChannel(FName ChannelId) const;
	UE_API void SetAutoKeyChannel(FName ChannelId, bool bEnabled);
	UE_API bool ShouldAutoKeyFullBody() const;
	UE_API void SetAutoKeyFullBody(bool bEnabled);
	UE_API bool ShouldAutoKeyEffector(EAnimGenOfflineEffector Effector) const;
	UE_API void SetAutoKeyEffector(EAnimGenOfflineEffector Effector, bool bEnabled);

public:
	UPROPERTY()
	TArray<TObjectPtr<UMovieSceneSection>> Sections;

	UPROPERTY()
	FAnimGenOfflineComponentLocator MainMeshLocator;

	UPROPERTY()
	FMovieSceneObjectBindingID MainMeshBinding;

	UPROPERTY()
	FTransform MainMeshToActor = FTransform::Identity;

	UPROPERTY()
	bool bOwnsCharacterActor = true;


#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FInstancedStruct CharacterSettings;
#endif

	// The persistent pose authoring track shared by this character's generator sections.
	UPROPERTY()
	TObjectPtr<UMovieSceneTrack> AuthoringControlRigTrack;

	UPROPERTY()
	bool bAuthoringControlRigTrackOwned = true;

	UPROPERTY()
	TObjectPtr<UMovieScene3DTransformTrack> AuthoringTransformTrack;

	// False when the authoring transform track existed on the binding before this track used it, so removal leaves it in place.
	UPROPERTY()
	bool bAuthoringTransformTrackOwned = true;

	UPROPERTY()
	TObjectPtr<UMovieScene3DTransformTrack> GeneratedTransformTrack;

	UPROPERTY()
	TArray<TObjectPtr<UMovieSceneSection>> GeneratedTrajectorySectionOrder;

	UPROPERTY()
	bool bAuthoringTransformEvalDisabled = false;

#if WITH_EDITORONLY_DATA
	// Original section display choices while an associated transform track is muted.
	UPROPERTY()
	TMap<TObjectPtr<UMovieScene3DTransformSection>, EShow3DTrajectory> SuppressedTrajectorySettings;
#endif

	// Values from tracks saved before channel IDs are migrated when the track loads.
	UPROPERTY()
	bool bAutoKeyFullBody = true;

	UPROPERTY()
	uint8 AutoKeyEffectors = 0;

	UPROPERTY()
	TArray<FName> AutoKeyChannelIds;

	UPROPERTY()
	bool bHasAutoKeyChannelIds = false;

	UPROPERTY(Transient)
	bool bEditingGeneratedPose = false;

	UPROPERTY(Transient)
	FFrameTime GeneratedPoseEditTime;

	UPROPERTY(Transient)
	TWeakObjectPtr<UMovieSceneSection> GeneratedPoseEditSection;

	uint64 ControlRigModeSerial = 0;

private:
	void InitializeAutoKeyChannelIds();
};

#undef UE_API
