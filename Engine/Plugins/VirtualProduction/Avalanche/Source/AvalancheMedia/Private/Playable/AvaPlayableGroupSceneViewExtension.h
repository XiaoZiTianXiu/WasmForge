// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"
#include "SceneTypes.h"
#include "SceneViewExtension.h"

class FAvaPlayableGroupSceneViewExtension final : public FSceneViewExtensionBase
{
public:
	FAvaPlayableGroupSceneViewExtension(const FAutoRegister& InAutoReg);
	virtual ~FAvaPlayableGroupSceneViewExtension() override = default;

	void SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView) override;
};
