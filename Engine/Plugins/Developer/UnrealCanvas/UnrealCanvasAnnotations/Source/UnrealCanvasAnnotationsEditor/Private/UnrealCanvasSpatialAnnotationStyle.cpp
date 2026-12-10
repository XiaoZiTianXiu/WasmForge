// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationStyle.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/LazySingleton.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateStyleMacros.h"

FUnrealCanvasSpatialAnnotationStyle& FUnrealCanvasSpatialAnnotationStyle::Get()
{
	return TLazySingleton<FUnrealCanvasSpatialAnnotationStyle>::Get();
}

void FUnrealCanvasSpatialAnnotationStyle::TearDown()
{
	TLazySingleton<FUnrealCanvasSpatialAnnotationStyle>::TearDown();
}

FUnrealCanvasSpatialAnnotationStyle::FUnrealCanvasSpatialAnnotationStyle()
	: FSlateStyleSet("UnrealCanvasSpatialAnnotationStyle")
{
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(UE_PLUGIN_NAME);
	check(Plugin.IsValid());

	ContentRootDir = Plugin->GetBaseDir() / TEXT("Resources/Icons");

	Set("UnrealCanvasSpatialAnnotation.Mode", new IMAGE_BRUSH_SVG("SpatialAnnotation", CoreStyleConstants::Icon16x16));
	Set("UnrealCanvasSpatialAnnotation.AnnotationList", new IMAGE_BRUSH_SVG("AnnotationList", CoreStyleConstants::Icon16x16));
	Set("UnrealCanvasSpatialAnnotation.TagActor", new IMAGE_BRUSH_SVG("TagActor", CoreStyleConstants::Icon16x16));
	Set("UnrealCanvasSpatialAnnotation.LabelVisibility", new IMAGE_BRUSH_SVG("TagVisibility", CoreStyleConstants::Icon16x16));

	// The app style has no cone primitive. This is the engine icon next to its other primitives.
	SetCoreContentRoot(FPaths::EngineContentDir() / TEXT("Editor/Slate"));
	Set("UnrealCanvasSpatialAnnotation.Cone", new CORE_IMAGE_BRUSH_SVG("Icons/AssetIcons/ModelingCone_16", CoreStyleConstants::Icon16x16));
}
