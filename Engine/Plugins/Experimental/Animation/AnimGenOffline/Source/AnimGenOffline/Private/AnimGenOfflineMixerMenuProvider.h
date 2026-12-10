// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMovieSceneAnimMixerItemMenuProvider.h"

namespace UE::AnimGenOffline
{
	/** The Generated Animation entry of an animation mixer layer's add menu, which adds the section with a pose generator. */
	class FAnimGenOfflineMixerMenuProvider : public IMovieSceneAnimMixerItemMenuProvider
	{
	public:
		virtual const UClass* GetHandledMixerItemClass() const override;
		virtual void PopulateAddMixerItemMenu(FMenuBuilder& MenuBuilder, TArray<FGuid> ObjectBindings, UMovieSceneTrack* Track,
			TSharedPtr<ISequencer> Sequencer, int32 RowIndex) override;
	};
}
