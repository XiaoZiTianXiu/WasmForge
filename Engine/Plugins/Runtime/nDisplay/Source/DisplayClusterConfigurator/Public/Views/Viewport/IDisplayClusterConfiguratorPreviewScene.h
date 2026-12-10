// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AdvancedPreviewScene.h"


class IDisplayClusterConfiguratorPreviewScene 
	: public FAdvancedPreviewScene
{
public:
	/** Constructor only here to pass ConstructionValues to base constructor */
	IDisplayClusterConfiguratorPreviewScene(ConstructionValues CVS)
		: FAdvancedPreviewScene(CVS)
	{ }

	virtual ~IDisplayClusterConfiguratorPreviewScene() = default;
};
