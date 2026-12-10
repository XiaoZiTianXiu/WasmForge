// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/SlateTypes.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"

namespace UE::AnimGenOffline
{
#define ANIMGENOFFLINE_IMAGE_BRUSH(RelativePath, ...) FSlateImageBrush(RootToContentDir(RelativePath, TEXT(".png")), __VA_ARGS__)

	FAnimGenOfflineStyle::FAnimGenOfflineStyle()
		: FSlateStyleSet("AnimGenOfflineEditorStyle")
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("AnimGenOffline"));
		if (ensure(Plugin.IsValid()))
		{
			const FString ResourceDir = FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources"));
			SetContentRoot(ResourceDir);
		}

		const FVector2D Icon16x16(16.0f, 16.0f);

		// Icons.
		Set("AnimGenOffline.ToolsMenuIcon", new ANIMGENOFFLINE_IMAGE_BRUSH("Icons/ToolsMenuIcon", Icon16x16));

		FSlateStyleRegistry::RegisterSlateStyle(*this);
	}

	FAnimGenOfflineStyle::~FAnimGenOfflineStyle()
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*this);
	}

	FAnimGenOfflineStyle& FAnimGenOfflineStyle::Get()
	{
		static FAnimGenOfflineStyle Instance;
		return Instance;
	}

#undef ANIMGENOFFLINE_IMAGE_BRUSH
} // namespace UE::AnimGenOffline
