// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Decorations/IMovieSceneDecorationMenuProvider.h"

// Decoration menu provider for layer weight (UMovieSceneLayerWeightDecoration).
// Adds a "Layer Weight" menu entry that creates a layer weight section spanning
// the current playback range.
class FLayerWeightDecorationMenuProvider : public IMovieSceneDecorationMenuProvider
{
public:

	virtual UClass* GetHandledDecorationClass() const override;
	virtual void PopulateAddDecorationMenu(FMenuBuilder& MenuBuilder, TObjectPtr<UObject> BoundObject, UMovieSceneDecorationContainerObject* DecorationContainer, TWeakPtr<ISequencer> InSequencer) override;
	virtual int32 GetDecorationMenuPriority() const override { return 50; }

private:

	void OnAddLayerWeight(UMovieSceneDecorationContainerObject* DecorationContainer, TWeakPtr<ISequencer> WeakSequencer);
};
