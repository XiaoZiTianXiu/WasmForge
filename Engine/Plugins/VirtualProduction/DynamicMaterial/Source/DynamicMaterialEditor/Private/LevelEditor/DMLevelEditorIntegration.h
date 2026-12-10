// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointerFwd.h"

class SDMMaterialDesigner;
class SDockTab;
class UWorld;

class FDMLevelEditorIntegration
{
public:
	static void Initialize();

	static void Shutdown();

	static TSharedPtr<SDMMaterialDesigner> GetMaterialDesignerForWorld(UWorld* InWorld);

	static TSharedPtr<SDockTab> InvokeTabForWorld(UWorld* InWorld);

private:
	static void OnMapTearDown(UWorld* InWorld);

	static void OnMapLoad(UWorld* InWorld);
};
