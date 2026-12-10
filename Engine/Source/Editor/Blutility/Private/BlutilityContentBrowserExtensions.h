// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// Integrate Blutility actions associated with existing engine types (e.g., Texture2D) into the content browser
class FBlutilityContentBrowserExtensions
{
public:
	static void InstallHooks();
	static void RegisterMenus();
	static void RemoveHooks();
};
