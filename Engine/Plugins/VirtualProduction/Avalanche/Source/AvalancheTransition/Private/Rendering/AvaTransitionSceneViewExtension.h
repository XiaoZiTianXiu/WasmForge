// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SceneViewExtension.h"

class FAvaTransitionSceneViewExtension : public FSceneViewExtensionBase
{
public:
	FAvaTransitionSceneViewExtension(const FAutoRegister& InAutoRegister)
		: FSceneViewExtensionBase(InAutoRegister)
	{
	}

	//~ Begin FSceneViewExtensionBase
	void SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView) override;
	//~ End FSceneViewExtensionBase
};
