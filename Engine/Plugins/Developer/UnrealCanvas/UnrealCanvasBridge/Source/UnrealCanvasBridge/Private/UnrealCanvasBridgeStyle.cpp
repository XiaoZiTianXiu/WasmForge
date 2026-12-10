// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBridgeStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"

#define UNREALCANVAS_IMAGE_BRUSH_SVG(RelativePath, ...) FSlateVectorImageBrush(RootToContentDir(RelativePath, TEXT(".svg")), __VA_ARGS__)

FUnrealCanvasBridgeStyle::FUnrealCanvasBridgeStyle()
	: FSlateStyleSet("UnrealCanvasBridgeStyle")
{
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealCanvasBridge"));
	if (ensure(Plugin.IsValid()))
	{
		SetContentRoot(FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources")));
	}

	const FVector2f Icon16x16(16.0f, 16.0f);
	const FVector2f Icon20x20(20.0f, 20.0f);
	const FVector2f Icon26x26(26.0f, 26.0f);

	Set("UnrealCanvasBridge.TabIcon", new UNREALCANVAS_IMAGE_BRUSH_SVG("Canvas_16", Icon16x16));
	Set("UnrealCanvasBridge.ToolbarIcon", new UNREALCANVAS_IMAGE_BRUSH_SVG("Canvas_20", Icon20x20));

	// Scene review agent glyph layers; see SceneReview::Glyph for how they stack.
	Set("UnrealCanvasBridge.AgentReview.Body", new UNREALCANVAS_IMAGE_BRUSH_SVG("AgentReviewBody", Icon26x26));
	Set("UnrealCanvasBridge.AgentReview.Arm", new UNREALCANVAS_IMAGE_BRUSH_SVG("AgentReviewArm", Icon26x26));
	Set("UnrealCanvasBridge.AgentReview.Wave", new UNREALCANVAS_IMAGE_BRUSH_SVG("AgentReviewWave", Icon26x26));
	Set("UnrealCanvasBridge.AgentReview.Details", new UNREALCANVAS_IMAGE_BRUSH_SVG("AgentReviewDetails", Icon26x26));

	FSlateStyleRegistry::RegisterSlateStyle(*this);
}

FUnrealCanvasBridgeStyle::~FUnrealCanvasBridgeStyle()
{
	FSlateStyleRegistry::UnRegisterSlateStyle(*this);
}

FUnrealCanvasBridgeStyle& FUnrealCanvasBridgeStyle::Get()
{
	static FUnrealCanvasBridgeStyle Instance;
	return Instance;
}

#undef UNREALCANVAS_IMAGE_BRUSH_SVG
