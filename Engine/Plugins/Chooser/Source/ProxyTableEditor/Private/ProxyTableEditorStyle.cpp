// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ProxyTableEditorStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleMacros.h"
#include "Styling/SlateStyleRegistry.h"

namespace UE::ProxyTableEditor
{
	
TSharedPtr< FProxyTableEditorStyle > FProxyTableEditorStyle::StyleInstance = nullptr;


FProxyTableEditorStyle::FProxyTableEditorStyle() :
	FSlateStyleSet("ProxyTableEditorStyle")
{
	const FVector2D Icon16x16(16.0f, 16.0f);
	const FVector2D Icon24x24(24.0f, 24.0f);
	const FVector2D Icon64x64(64.0f, 64.0f);

	SetContentRoot(FPaths::EnginePluginsDir() / TEXT("Chooser/Content"));
	SetCoreContentRoot(FPaths::EngineContentDir() / TEXT(""));

	// proxy asset icon
	Set("ProxyTableEditor.ProxyAssetIconLarge", new IMAGE_BRUSH_SVG("ProxyAsset_64", Icon24x24));

	// Class icon/thumbnail so FSlateIconFinder::FindIconForClass resolves an icon for UProxyAsset. The content browser
	// tile still uses the AssetDefinition's GetThumbnailBrush, which takes precedence over these.
	Set("ClassIcon.ProxyAsset", new IMAGE_BRUSH_SVG("ProxyAsset_64", Icon16x16));
	Set("ClassThumbnail.ProxyAsset", new IMAGE_BRUSH_SVG("ProxyAsset_64", Icon64x64));
	// proxy sequence icon
	Set("ProxyTableEditor.ProxyAnimSequenceIconLarge", new IMAGE_BRUSH_SVG("ProxyAnimSequence_64", Icon24x24));

	// proxy table icon
	Set("ProxyTableEditor.ProxyTableIconLarge", new IMAGE_BRUSH_SVG("ProxyTable_64", Icon24x24));
}

void FProxyTableEditorStyle::Initialize()
{
	if (!StyleInstance.IsValid())
	{
		StyleInstance = MakeShared<FProxyTableEditorStyle>();
		FSlateStyleRegistry::RegisterSlateStyle(*StyleInstance);
	}
}

void FProxyTableEditorStyle::Shutdown()
{
	FSlateStyleRegistry::UnRegisterSlateStyle(*StyleInstance);
	ensure(StyleInstance.IsUnique());
	StyleInstance.Reset();
}

const ISlateStyle& FProxyTableEditorStyle::Get()
{
	return *StyleInstance;
}

}