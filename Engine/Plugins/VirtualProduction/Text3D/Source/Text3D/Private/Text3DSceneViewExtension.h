// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SceneViewExtension.h"

namespace UE::Text3D
{

/** Scene view extensions to hide any primitive managed by Text3D that is still under construction */
class FText3DSceneViewExtension : public FSceneViewExtensionBase
{
public:
	explicit FText3DSceneViewExtension(const FAutoRegister& InAutoRegister)
		: FSceneViewExtensionBase(InAutoRegister)
	{
	}

protected:
	//~ Begin FSceneViewExtensionBase
	virtual void SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView) override;
	virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override;
	//~ End FSceneViewExtensionBase
};

} // UE::Text3D
