// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FAdvancedRenamerLevelEditorIntegration
{
public:
	static void Initialize();
	static void Shutdown();

private:
	static void InitializeMenu();
	static void ShutdownMenu();
};
