// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimTimeline/AnimTimelineTrack.h"

class SAnimCompositePanel;
class SVerticalBox;

class FAnimTimelineTrack_CompositeRoot : public FAnimTimelineTrack
{
	ANIMTIMELINE_DECLARE_TRACK(FAnimTimelineTrack_CompositeRoot, FAnimTimelineTrack);

public:
	FAnimTimelineTrack_CompositeRoot(const TSharedPtr<FAnimModel>& InModel);
};

/** A timeline track that re-uses the legacy panel widget to display anim composite sections */
class FAnimTimelineTrack_CompositePanel : public FAnimTimelineTrack
{
	ANIMTIMELINE_DECLARE_TRACK(FAnimTimelineTrack_CompositePanel, FAnimTimelineTrack);

public:
	FAnimTimelineTrack_CompositePanel(const TSharedRef<FAnimModel>& InModel);

	/** FAnimTimelineTrack interface */
	virtual TSharedRef<SWidget> GenerateContainerWidgetForTimeline() override;
	virtual bool SupportsFiltering() const override { return false; }

	TSharedPtr<SAnimCompositePanel> GetAnimCompositePanel() { return AnimCompositePanel; }

private:
	/** The legacy composite panel */
	TSharedPtr<SAnimCompositePanel> AnimCompositePanel;
};
