// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "MaterialXBase.h"
#include "Nodes/InterchangeBaseNodeContainer.h"
#include "InterchangeLightNode.h"

class UInterchangeSceneNode;

class FMaterialXLightShaderAbstract : public FMaterialXBase
{
protected:

	FMaterialXLightShaderAbstract(UInterchangeBaseNodeContainer& BaseNodeContainer);

	virtual void PreTranslate();

	virtual void PostTranslate();

	FTransform Transform;
	MaterialX::NodePtr LightShaderNode;
	UInterchangeSceneNode* SceneNode;
	UInterchangeBaseLightNode* LightNode;
};
#endif