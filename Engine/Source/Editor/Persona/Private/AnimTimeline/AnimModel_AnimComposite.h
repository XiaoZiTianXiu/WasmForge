// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimTimeline/AnimModel_AnimSequenceBase.h"

class UAnimComposite;

/** Anim model for an anim composite */
class FAnimModel_AnimComposite : public FAnimModel_AnimSequenceBase
{
public:
	FAnimModel_AnimComposite(const TSharedRef<IPersonaPreviewScene>& InPreviewScene, const TSharedRef<IEditableSkeleton>& InEditableSkeleton, const TSharedRef<FUICommandList>& InCommandList, UAnimComposite* InAnimComposite);

	/** FAnimModel interface */
	virtual void RefreshTracks() override;
	virtual UAnimSequenceBase* GetAnimSequenceBase() const override;
	virtual void RecalculateSequenceLength() override;
	virtual float CalculateSequenceLengthOfEditorObject() const override;
	virtual void RefreshSnapTimes() override;

private:
	/** The anim composite we wrap */
	UAnimComposite* AnimComposite;

	/** Root track for the composite */
	TSharedPtr<FAnimTimelineTrack> CompositeRoot;
};
