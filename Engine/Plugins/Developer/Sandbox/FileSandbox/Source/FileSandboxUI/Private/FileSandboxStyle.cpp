// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FileSandboxStyle.h"

#include "Styling/SlateStyleMacros.h"
#include "Styling/SlateStyleRegistry.h"

namespace UE::FileSandboxUI
{
FFileSandboxStyle& FFileSandboxStyle::Get()
{
	static FFileSandboxStyle Style;
	return Style;
}

FFileSandboxStyle::FFileSandboxStyle()
	: FSlateStyleSet("FileSandboxStyle")
{
	const FString PluginContentDir = FPaths::EnginePluginsDir() / TEXT("Developer") / TEXT("Sandbox") / TEXT("FileSandboxCore") / TEXT("Content");
	const FString EngineEditorSlateDir = FPaths::EngineContentDir() / TEXT("Editor") / TEXT("Slate");
	SetContentRoot(PluginContentDir);
	SetCoreContentRoot(EngineEditorSlateDir);
	
	Set("FileSandbox.TranslucentBackground", new FSlateColorBrush(FLinearColor(0.f, 0.f, 0.f, 0.6f)));
	
	FSlateStyleRegistry::RegisterSlateStyle(*this);
}

FFileSandboxStyle::~FFileSandboxStyle()
{
	FSlateStyleRegistry::UnRegisterSlateStyle(*this);
}
}
