// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DrawSplineTool.h"
#include "Math/Range.h"
#include "Misc/FrameNumber.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"
#include "AnimGenOfflineDrawSplineTool.generated.h"

class FMenuBuilder;
class ISequencer;
class UAnimGenOfflineGeneratorSection;
class UMovieScene;
class UMovieSceneSequence;

namespace UE::AnimGenOffline
{
	// How many keys ClearTargetKeysForNewPath removed.
	struct FAnimGenOfflineClearedTargetKeys
	{
		int32 NumTargetTransformKeys = 0;
		int32 NumPoseTargetKeys = 0;
		int32 NumControlRigKeys = 0;
	};

	// Removes the target keys a new path makes obsolete, inside the transaction of the caller: always the target transform keys.
	// bRemovePoseTargets also removes the pose target keys, their stored targets and the rig keys in ControlRigKeyRange.
	FAnimGenOfflineClearedTargetKeys ClearTargetKeysForNewPath(UMovieScene& MovieScene, UAnimGenOfflineGeneratorSection& Section,
		bool bRemovePoseTargets, const TRange<FFrameNumber>& ControlRigKeyRange);

	void AddDrawSplineMenuEntry(FMenuBuilder& MenuBuilder, TWeakPtr<ISequencer> Sequencer,
		TWeakObjectPtr<UAnimGenOfflineGeneratorSection> Section);
	bool CanDrawSpline(ISequencer& Sequencer, const UAnimGenOfflineGeneratorSection& Section);
	bool StartDrawSpline(TSharedRef<ISequencer> Sequencer, UAnimGenOfflineGeneratorSection& Section);
}

UCLASS(Transient)
class UAnimGenOfflineDrawSplineTool : public UDrawSplineTool
{
	GENERATED_BODY()

public:
	UAnimGenOfflineDrawSplineTool();

	virtual void Setup() override;
	virtual bool CanAccept() const override;
	virtual void Shutdown(EToolShutdownType ShutdownType) override;
	virtual void OnPropertyModified(UObject* PropertySet, FProperty* Property) override;

	TWeakPtr<ISequencer> Sequencer;
	TWeakObjectPtr<UAnimGenOfflineGeneratorSection> Section;
	FName PreviousMode;
	TWeakObjectPtr<UMovieSceneSequence> Sequence;

private:
	friend class FAnimGenOfflineDrawSplineTest;

	UDrawSplineToolProperties* GetSplineSettings() const;
	TFunction<bool()> ConfirmTargetKeyRemoval;
};

UCLASS(Transient)
class UAnimGenOfflineDrawSplineToolBuilder : public UDrawSplineToolBuilder
{
	GENERATED_BODY()

public:
	virtual USingleSelectionMeshEditingTool* CreateNewTool(const FToolBuilderState& SceneState) const override;

	TWeakPtr<ISequencer> Sequencer;
	TWeakObjectPtr<UAnimGenOfflineGeneratorSection> Section;
	FName PreviousMode;
};
