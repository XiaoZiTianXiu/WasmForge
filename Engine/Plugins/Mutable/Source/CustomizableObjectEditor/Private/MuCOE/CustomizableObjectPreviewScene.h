// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AdvancedPreviewScene.h"

class UStaticMeshComponent;

class FCustomizableObjectPreviewScene : public FAdvancedPreviewScene
{
public:
	/** Parameter constructor */
	FCustomizableObjectPreviewScene(ConstructionValues CVS, float InFloorOffset = 0.0f);

	/** Destructor */
	virtual ~FCustomizableObjectPreviewScene();

	/** Getter of SkyComponent */
	UStaticMeshComponent* GetSkyComponent();
};