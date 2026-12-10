// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosCachingEditorStyle.h"

#include "Brushes/SlateImageBrush.h"
#include "Styling/SlateStyleMacros.h"
#include "Misc/Paths.h"
#include "Styling/SlateStyleRegistry.h"

FName FChaosCachingEditorStyle::StyleName("ChaosCachingEditorStyle");

FChaosCachingEditorStyle::FChaosCachingEditorStyle()
	: FSlateStyleSet(StyleName)
{
	const FVector2D IconSize(20.0f, 20.0f);
	const FVector2D LabelIconSize(16.0f, 16.0f);

	SetContentRoot(FPaths::EnginePluginsDir() / TEXT("Experimental/ChaosCaching/Content"));
	SetCoreContentRoot(FPaths::EngineContentDir() / TEXT("Editor/Slate"));
	Set("ChaosCachingEditor.Fracture", new IMAGE_BRUSH_SVG("fracture", LabelIconSize));

	FSlateStyleRegistry::RegisterSlateStyle(*this);
}

FChaosCachingEditorStyle::~FChaosCachingEditorStyle()
{
	FSlateStyleRegistry::UnRegisterSlateStyle(*this);
}

FChaosCachingEditorStyle& FChaosCachingEditorStyle::Get()
{
	static FChaosCachingEditorStyle Inst;
	return Inst;
}


