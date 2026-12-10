// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMovieSceneAnimMixerBakeProvider.h"

/**
 * Concrete implementation of IMovieSceneAnimMixerBakeProvider.
 * Delegates to UE::ControlRig::BuildBakeToControlRigMenu() and manages
 * FControlRigEditMode activation after a successful bake.
 */
class FMixedControlRigBakeProvider : public IMovieSceneAnimMixerBakeProvider
{
public:
	virtual void BuildBakeToControlRigMenuSection(
		FMenuBuilder& MenuBuilder,
		const FAnimMixerBakeMenuParams& Params) override;

	virtual UMovieSceneTrack* BakeToControlRig(
		const FAnimMixerBakeMenuParams& Params,
		UObject* ControlRigAsset,
		FText* OutError) override;
};
