// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TweeningUtilsStyle.h"

#include "Math/Abstraction/KeyBlendingAbstraction.h"
#include "Styling/SlateStyleMacros.h"
#include "Styling/SlateStyleRegistry.h"
#include "Widgets/TweenSliderStyle.h"

namespace UE::TweeningUtilsEditor
{
FTweeningUtilsStyle& FTweeningUtilsStyle::Get()
{
	static FTweeningUtilsStyle Style;
	return Style;
}

FTweeningUtilsStyle::FTweeningUtilsStyle()
	: FSlateStyleSet("TweeningUtilsStyle")
{
	const FString PluginContentDir = FPaths::EnginePluginsDir() / TEXT("Animation") / TEXT("TweeningUtils") / TEXT("Resources");
	const FString EngineEditorSlateDir = FPaths::EngineContentDir() / TEXT("Editor") / TEXT("Slate");
	SetContentRoot(PluginContentDir);
	SetCoreContentRoot(EngineEditorSlateDir);
	
	const FVector2D Icon20x20(20.0f, 20.0f);
	
	// Tween - Slider colors
	static_assert(static_cast<int32>(EBlendFunction::Num) == 15, "Add a color here");
	const FLinearColor ControlsToTweenTint(FColor(247, 216, 43));
	const FLinearColor PushPullTint(FColor(95, 227, 103));
	const FLinearColor BlendNeighborTint(FColor(187, 107, 240));
	const FLinearColor BlendRelativeTint(FColor(134, 138, 253));
	const FLinearColor BlendEaseTint(FColor(225, 102, 182));
	const FLinearColor EasyEaseTint(FColor(255, 175, 100));
	const FLinearColor BlendToTrajectoryTint(FColor(140, 200, 255));
	const FLinearColor SmoothRoughTint(FColor(68,213, 191));
	const FLinearColor TimeOffsetTint(FColor(254, 133, 57));
	const FLinearColor BlendToNoiseTint(FColor(180, 120, 220));
	const FLinearColor BlendToWaveTint(FColor(90, 190, 220));
	const FLinearColor BlendToBufferTint(FColor(235, 160, 70));
	const FLinearColor ScaleFromNeighborLeftTint(FColor(120, 200, 240));
	const FLinearColor ScaleFromNeighborRightTint(FColor(240, 200, 120));
	const FLinearColor BlendToMirrorTint(FColor(236, 118, 128));
	Set("TweeningUtils.SetControlsToTween.Color", ControlsToTweenTint);
	Set("TweeningUtils.SetTweenPushPull.Color", PushPullTint);
	Set("TweeningUtils.SetTweenBlendNeighbor.Color", BlendNeighborTint);
	Set("TweeningUtils.SetTweenBlendRelative.Color", BlendRelativeTint);
	Set("TweeningUtils.SetTweenBlendEase.Color", BlendEaseTint);
	Set("TweeningUtils.SetTweenEasyEase.Color", EasyEaseTint);
	Set("TweeningUtils.SetTweenBlendToTrajectory.Color", BlendToTrajectoryTint);
	Set("TweeningUtils.SetTweenSmoothRough.Color", SmoothRoughTint);
	Set("TweeningUtils.SetTweenTimeOffset.Color", TimeOffsetTint);
	Set("TweeningUtils.SetTweenBlendToNoise.Color", BlendToNoiseTint);
	Set("TweeningUtils.SetTweenBlendToWave.Color", BlendToWaveTint);
	Set("TweeningUtils.SetTweenBlendToBuffer.Color", BlendToBufferTint);
	Set("TweeningUtils.SetTweenScaleFromNeighborLeft.Color", ScaleFromNeighborLeftTint);
	Set("TweeningUtils.SetTweenScaleFromNeighborRight.Color", ScaleFromNeighborRightTint);
	Set("TweeningUtils.SetTweenBlendToMirror.Color", BlendToMirrorTint);


	// Tween - Commands
	static_assert(static_cast<int32>(EBlendFunction::Num) == 15, "Add command style");
	Set("TweeningUtils.SetControlsToTween", new IMAGE_BRUSH_SVG("Icons/CurveTween_16", Icon20x20, ControlsToTweenTint));
	Set("TweeningUtils.SetTweenPushPull", new IMAGE_BRUSH_SVG("Icons/CurvePushPull_16", Icon20x20, PushPullTint));
	Set("TweeningUtils.SetTweenBlendNeighbor", new IMAGE_BRUSH_SVG("Icons/CurveBlendNeighbor_16", Icon20x20, BlendNeighborTint));
	Set("TweeningUtils.SetTweenBlendRelative", new IMAGE_BRUSH_SVG("Icons/CurveMoveRelative_16", Icon20x20, BlendRelativeTint));
	Set("TweeningUtils.SetTweenBlendEase", new IMAGE_BRUSH_SVG("Icons/CurveBlendEase_16", Icon20x20, BlendEaseTint));
	Set("TweeningUtils.SetTweenEasyEase", new IMAGE_BRUSH_SVG("Icons/CurveBlendEase_16", Icon20x20, EasyEaseTint));
	Set("TweeningUtils.SetTweenBlendToTrajectory", new IMAGE_BRUSH_SVG("Icons/CurveBlendEase_16", Icon20x20, BlendToTrajectoryTint));
	Set("TweeningUtils.SetTweenSmoothRough", new IMAGE_BRUSH_SVG("Icons/CurveSmoothRough_16", Icon20x20, SmoothRoughTint));
	Set("TweeningUtils.SetTweenTimeOffset", new IMAGE_BRUSH_SVG("Icons/CurveTimeOffset_16", Icon20x20, TimeOffsetTint));
	Set("TweeningUtils.SetTweenBlendToNoise", new IMAGE_BRUSH_SVG("Icons/CurveSmoothRough_16", Icon20x20, BlendToNoiseTint));
	Set("TweeningUtils.SetTweenBlendToWave", new IMAGE_BRUSH_SVG("Icons/CurveTimeOffset_16", Icon20x20, BlendToWaveTint));
	Set("TweeningUtils.SetTweenBlendToBuffer", new IMAGE_BRUSH_SVG("Icons/CurveTween_16", Icon20x20, BlendToBufferTint));
	Set("TweeningUtils.SetTweenScaleFromNeighborLeft", new IMAGE_BRUSH_SVG("Icons/CurveBlendNeighbor_16", Icon20x20, ScaleFromNeighborLeftTint));
	Set("TweeningUtils.SetTweenScaleFromNeighborRight", new IMAGE_BRUSH_SVG("Icons/CurveBlendNeighbor_16", Icon20x20, ScaleFromNeighborRightTint));
	Set("TweeningUtils.SetTweenBlendToMirror", new IMAGE_BRUSH_SVG("Icons/CurveMoveRelative_16", Icon20x20, BlendToMirrorTint));
	Set("TweeningUtils.ToggleOvershootMode", new IMAGE_BRUSH_SVG("Icons/SliderOvershoot_20", Icon20x20));

	// Tween - Icons (no tint)
	static_assert(static_cast<int32>(EBlendFunction::Num) == 15, "Add untinted icon here");
	Set("TweeningUtils.SetControlsToTween.Icon", new IMAGE_BRUSH_SVG("Icons/CurveTween_16", Icon20x20));
	Set("TweeningUtils.SetTweenPushPull.Icon", new IMAGE_BRUSH_SVG("Icons/CurvePushPull_16", Icon20x20));
	Set("TweeningUtils.SetTweenBlendNeighbor.Icon", new IMAGE_BRUSH_SVG("Icons/CurveBlendNeighbor_16", Icon20x20));
	Set("TweeningUtils.SetTweenBlendRelative.Icon", new IMAGE_BRUSH_SVG("Icons/CurveMoveRelative_16", Icon20x20));
	Set("TweeningUtils.SetTweenBlendEase.Icon", new IMAGE_BRUSH_SVG("Icons/CurveBlendEase_16", Icon20x20));
	Set("TweeningUtils.SetTweenEasyEase.Icon", new IMAGE_BRUSH_SVG("Icons/CurveBlendEase_16", Icon20x20));
	Set("TweeningUtils.SetTweenBlendToTrajectory.Icon", new IMAGE_BRUSH_SVG("Icons/CurveBlendEase_16", Icon20x20));
	Set("TweeningUtils.SetTweenSmoothRough.Icon", new IMAGE_BRUSH_SVG("Icons/CurveSmoothRough_16", Icon20x20));
	Set("TweeningUtils.SetTweenTimeOffset.Icon", new IMAGE_BRUSH_SVG("Icons/CurveTimeOffset_16", Icon20x20));
	Set("TweeningUtils.SetTweenBlendToNoise.Icon", new IMAGE_BRUSH_SVG("Icons/CurveSmoothRough_16", Icon20x20));
	Set("TweeningUtils.SetTweenBlendToWave.Icon", new IMAGE_BRUSH_SVG("Icons/CurveTimeOffset_16", Icon20x20));
	Set("TweeningUtils.SetTweenBlendToBuffer.Icon", new IMAGE_BRUSH_SVG("Icons/CurveTween_16", Icon20x20));
	Set("TweeningUtils.SetTweenScaleFromNeighborLeft.Icon", new IMAGE_BRUSH_SVG("Icons/CurveBlendNeighbor_16", Icon20x20));
	Set("TweeningUtils.SetTweenScaleFromNeighborRight.Icon", new IMAGE_BRUSH_SVG("Icons/CurveBlendNeighbor_16", Icon20x20));
	Set("TweeningUtils.SetTweenBlendToMirror.Icon", new IMAGE_BRUSH_SVG("Icons/CurveMoveRelative_16", Icon20x20));

	// Tween - Slider visuals
	Set("TweenSlider", FTweenSliderStyle());
	
	FSlateStyleRegistry::RegisterSlateStyle(*this);
}

FTweeningUtilsStyle::~FTweeningUtilsStyle()
{
	FSlateStyleRegistry::UnRegisterSlateStyle(*this);
}
}
