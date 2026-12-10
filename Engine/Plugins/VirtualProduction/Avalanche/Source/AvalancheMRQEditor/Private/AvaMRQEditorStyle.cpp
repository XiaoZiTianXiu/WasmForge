// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaMRQEditorStyle.h"
#include "Brushes/SlateImageBrush.h"
#include "Misc/Paths.h"
#include "Styling/SlateStyleMacros.h"
#include "Styling/SlateStyleRegistry.h"

FAvaMRQEditorStyle::FAvaMRQEditorStyle()
	: FSlateStyleSet(TEXT("AvaMRQEditor"))
{
	const FVector2f Icon20(20.f);

	SetContentRoot(FPaths::EngineContentDir() / TEXT("Editor/Slate"));
	SetCoreContentRoot(FPaths::EngineContentDir() / TEXT("Slate"));

	Set("AvaMRQEditor.RenderSelectedPages", new IMAGE_BRUSH_SVG("Starship/MainToolbar/cinematics", Icon20));

	FSlateStyleRegistry::RegisterSlateStyle(*this);
}

FAvaMRQEditorStyle::~FAvaMRQEditorStyle()
{
	FSlateStyleRegistry::UnRegisterSlateStyle(*this);
}
