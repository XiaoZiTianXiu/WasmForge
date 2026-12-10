// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TerminalStyle.h"

#include "Interfaces/IPluginManager.h"
#include "Math/Vector2D.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleMacros.h"
#include "Styling/SlateStyleRegistry.h"

#define RootToContentDir Style->RootToContentDir

TSharedPtr<FSlateStyleSet> FTerminalStyle::StyleInstance = nullptr;

void FTerminalStyle::Initialize()
{
	if (!StyleInstance.IsValid())
	{
		StyleInstance = Create();
		FSlateStyleRegistry::RegisterSlateStyle(*StyleInstance);
	}
}

void FTerminalStyle::Shutdown()
{
	if (StyleInstance.IsValid())
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*StyleInstance);
		ensure(StyleInstance.IsUnique());
		StyleInstance.Reset();
	}
}

FName FTerminalStyle::GetStyleSetName()
{
	static const FName StyleSetName(TEXT("TerminalStyle"));
	return StyleSetName;
}

TSharedRef<FSlateStyleSet> FTerminalStyle::Create()
{
	TSharedRef<FSlateStyleSet> Style = MakeShared<FSlateStyleSet>(GetStyleSetName());
	Style->SetContentRoot(IPluginManager::Get().FindPlugin(UE_PLUGIN_NAME)->GetBaseDir() / TEXT("Resources"));

	const FVector2f Icon16x16(16.0f, 16.0f);

	Style->Set("Terminal.TabIcon", new IMAGE_BRUSH_SVG(TEXT("TerminalPlugin_16"), Icon16x16));

	return Style;
}

#undef RootToContentDir
