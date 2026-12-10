// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMovieSceneAnimMixerItemMenuProvider.h"

// Menu provider for adding bus sections to Animation Mixer layers.
// Shows a submenu with known bus names plus a "New Bus..." entry.
class FAnimBusSectionMenuProvider : public IMovieSceneAnimMixerItemMenuProvider
{
public:
	virtual const UClass* GetHandledMixerItemClass() const override;
	virtual void PopulateAddMixerItemMenu(FMenuBuilder& MenuBuilder, TArray<FGuid> ObjectBindings, UMovieSceneTrack* Track, TSharedPtr<ISequencer> Sequencer, int32 RowIndex) override;
	virtual int32 GetMixerItemMenuPriority() const override { return 50; }
};
