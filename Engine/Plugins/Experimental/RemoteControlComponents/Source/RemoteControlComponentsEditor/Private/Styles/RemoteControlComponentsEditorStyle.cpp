// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RemoteControlComponentsEditorStyle.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Styling/SlateStyleMacros.h"
#include "Styling/SlateStyleRegistry.h"

FRemoteControlComponentsEditorStyle::FRemoteControlComponentsEditorStyle()
	: FSlateStyleSet(TEXT("RemoteControlComponentsEditor"))
{
	const FVector2f Icon16x16(16.f, 16.f);
	
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(UE_PLUGIN_NAME);
	check(Plugin.IsValid());

	ContentRootDir = FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources"));

	Set("ClassIcon.RemoteControlTrackerComponent", new IMAGE_BRUSH_SVG("EditorIcons/RemoteControlTracker", Icon16x16));

	FSlateStyleRegistry::RegisterSlateStyle(*this);
}

FRemoteControlComponentsEditorStyle::~FRemoteControlComponentsEditorStyle()
{
	FSlateStyleRegistry::UnRegisterSlateStyle(*this);
}
