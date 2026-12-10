// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AdvancedPreviewScene.h"

#define UE_API RIGMAPPEREDITOR_API

class FRigMapperPreviewViewModel;

/**
 * Preview world hosting the source and target skeletal meshes for the cross-rig live preview.
 *
 * Ticks every editor frame via FTickableEditorObject, independent of viewport focus. Tick() drives the
 * mapping: once the world (and both preview components' anim graphs) has updated, it asks its view
 * model to push the source's evaluated curves through the definition onto the target.
 */
class FRigMapperPreviewScene : public FAdvancedPreviewScene
{
public:
	UE_API explicit FRigMapperPreviewScene(ConstructionValues CVS);
	UE_API virtual ~FRigMapperPreviewScene() override;

	//~ FTickableEditorObject interface (via FAdvancedPreviewScene)
	UE_API virtual void Tick(float InDeltaTime) override;
	//~ End of FTickableEditorObject interface

	/**
	 * Sets the view model to drive each tick.
	 *
	 * @param InViewModel View model to tick. Held weakly: this scene must not keep it alive, since the
	 *                    owning toolkit tab may close before the scene is destroyed.
	 */
	void SetViewModel(const TWeakPtr<FRigMapperPreviewViewModel>& InViewModel)
	{
		ViewModelPtr = InViewModel;
	}

private:
	TWeakPtr<FRigMapperPreviewViewModel> ViewModelPtr;
};

#undef UE_API
