// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "USDClassesEditorModule.h"

#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "USDClassesEditorModule"

class FUsdClassesEditorModule : public IUsdClassesEditorModule
{
};

IMPLEMENT_MODULE(FUsdClassesEditorModule, USDClassesEditor);

#undef LOCTEXT_NAMESPACE
