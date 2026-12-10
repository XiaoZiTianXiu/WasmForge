// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GaussianSplatRenderer.h"

class FGaussianSplatSceneViewExtensionRenderer : public IGaussianSplatRenderer
{
public:
	virtual bool IsSupportedOn(EShaderPlatform Platform) const override;

	virtual void OnComponentRegistered(UGaussianSplatComponent* Component) override;
	virtual void OnComponentUnregistered(UGaussianSplatComponent* Component) override;
};
