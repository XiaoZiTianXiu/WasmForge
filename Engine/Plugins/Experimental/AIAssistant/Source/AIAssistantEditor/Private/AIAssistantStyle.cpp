// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "AIAssistantStyle.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/StyleColors.h"
#include "Framework/Application/SlateApplication.h"
#include "Slate/SlateGameResources.h"
#include "Interfaces/IPluginManager.h"
#include "Styling/SlateStyleMacros.h"


#define RootToContentDir Style->RootToContentDir


TSharedPtr<FSlateStyleSet> FAIAssistantStyle::StyleInstance = nullptr;


static const FVector2D Icon14x14(14.0f, 14.0f);
static const FVector2D Icon16x16(16.0f, 16.0f);
static const FVector2D Icon18x18(18.0f, 18.0f);
static const FVector2D Icon20x20(20.0f, 20.0f);


void FAIAssistantStyle::Initialize()
{
	if (!StyleInstance.IsValid())
	{
		StyleInstance = Create();
		FSlateStyleRegistry::RegisterSlateStyle(*StyleInstance);
	}
}


void FAIAssistantStyle::Shutdown()
{
	if (StyleInstance.IsValid())
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*StyleInstance);
		ensure(StyleInstance.IsUnique());
		StyleInstance.Reset();
	}
}


FName FAIAssistantStyle::GetStyleSetName()
{
	static FName StyleSetName(TEXT("AIAssistantStyle"));
	return StyleSetName;
}


TSharedRef<FSlateStyleSet> FAIAssistantStyle::Create()
{
	TSharedRef<FSlateStyleSet> Style = MakeShareable(new FSlateStyleSet("AIAssistantStyle"));
	Style->SetContentRoot(IPluginManager::Get().FindPlugin(UE_PLUGIN_NAME)->GetBaseDir() / TEXT("Resources") / TEXT("Icons"));
		
	Style->Set("AIAssistant.OpenPluginWindow", new IMAGE_BRUSH_SVG(TEXT("AIAssistant"), Icon16x16));
	Style->Set("AIAssistant.Copy", new IMAGE_BRUSH_SVG(TEXT("Copy"), Icon18x18));

	// Badges that lead the "Ask AI" status bar button, in a 16x16 spot. Neither is larger than
	// that, so switching between them does not resize the button. The attention badge is white
	// so the status bar can tint it.
	Style->Set(
		"AIAssistant.Badge.Unread",
		new FSlateRoundedBoxBrush(FStyleColors::AccentBlue, 8.0f, FVector2f(16.0f, 16.0f)));
	Style->Set("AIAssistant.Badge.Attention", new IMAGE_BRUSH_SVG(TEXT("AttentionBadge"), Icon14x14));

	return Style;
}


void FAIAssistantStyle::ReloadTextures()
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().GetRenderer()->ReloadTextureResources();
	}
}


const ISlateStyle& FAIAssistantStyle::Get()
{
	return *StyleInstance;
}
