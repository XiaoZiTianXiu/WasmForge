// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "SViewportToolBar.h"

class FPixWinPluginModule;
class FExtensionBase;
class FExtensibilityManager;
class FExtender;
class FToolBarBuilder;

class FPixWinPluginEditorExtension
{
public:
	FPixWinPluginEditorExtension(FPixWinPluginModule* ThePlugin);
	~FPixWinPluginEditorExtension();

private:
	void Initialize(FPixWinPluginModule* ThePlugin);
};

#endif //WITH_EDITOR
