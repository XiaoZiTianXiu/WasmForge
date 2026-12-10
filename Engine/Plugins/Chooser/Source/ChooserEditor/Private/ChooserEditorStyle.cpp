// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChooserEditorStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleMacros.h"
#include "Styling/SlateStyleRegistry.h"

namespace UE::ChooserEditor
{
	
TSharedPtr< FChooserEditorStyle > FChooserEditorStyle::StyleInstance = nullptr;


FChooserEditorStyle::FChooserEditorStyle() :
	FSlateStyleSet("ChooserEditorStyle")
{
	const FVector2D Icon16x16(16.0f, 16.0f);
	const FVector2D Icon24x24(24.0f, 24.0f);
	const FVector2D Icon64x64(64.0f, 64.0f);

	SetContentRoot(FPaths::EnginePluginsDir() / TEXT("Chooser/Content"));
	SetCoreContentRoot(FPaths::EngineContentDir() / TEXT(""));

	// content browser icon
	Set("ChooserEditor.ChooserTableIconLarge", new IMAGE_BRUSH_SVG("ChooserIcon_24", Icon24x24));

	// tab icon
	Set("ChooserEditor.ChooserTableIconSmall", new IMAGE_BRUSH_SVG("Chooser", Icon16x16));

	// Class icon/thumbnail so FSlateIconFinder::FindIconForClass resolves an icon for UChooserTable and its subclasses
	// (e.g. UUAFAnimChooserTable). The content browser tile still uses the AssetDefinition's GetThumbnailBrush, which
	// takes precedence over these.
	Set("ClassIcon.ChooserTable", new IMAGE_BRUSH_SVG("Chooser", Icon16x16));
	Set("ClassThumbnail.ChooserTable", new IMAGE_BRUSH_SVG("ChooserIcon_24", Icon64x64));
	
	Set("ChooserEditor.FallbackIcon", new IMAGE_BRUSH_SVG("Fallback", Icon16x16));
	
	// content browser icon
	Set("ChooserEditor.NestedChooserIcon", new IMAGE_BRUSH_SVG("NestedChooser", Icon16x16));
}

void FChooserEditorStyle::Initialize()
{
	if (!StyleInstance.IsValid())
	{
		StyleInstance = MakeShared<FChooserEditorStyle>();
		FSlateStyleRegistry::RegisterSlateStyle(*StyleInstance);
	}
}

void FChooserEditorStyle::Shutdown()
{
	FSlateStyleRegistry::UnRegisterSlateStyle(*StyleInstance);
	ensure(StyleInstance.IsUnique());
	StyleInstance.Reset();
}

const ISlateStyle& FChooserEditorStyle::Get()
{
	return *StyleInstance;
}

}