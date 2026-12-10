// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"

// Dummy module, currently only used by Viewport Toolbar to show/hide the "Use Experimental Gizmos" entry.
class FGizmoSettingsModule : public IModuleInterface
{
};

IMPLEMENT_MODULE(FGizmoSettingsModule, GizmoSettings)
