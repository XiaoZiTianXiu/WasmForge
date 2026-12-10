// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "XRVisualizationModule.h"
#include "Modules/ModuleManager.h"

class FXRVisualizationModule : public IModuleInterface
{
};

IMPLEMENT_MODULE(FXRVisualizationModule, XRVisualization);

DEFINE_LOG_CATEGORY(LogXRVisual);
