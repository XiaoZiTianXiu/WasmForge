// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettingsBackedByCVars.h"
#include "UnrealCanvasSpatialAnnotationsSettings.generated.h"

UENUM()
enum class EUnrealCanvasAnnotationCaptureStage : uint8
{
	PrePostProcess = 0 UMETA(DisplayName = "Pre Post-Process (linear HDR)"),
	PostTonemap    = 1 UMETA(DisplayName = "Post Tonemap"),
	PostFinal      = 2 UMETA(DisplayName = "Post Final (after FXAA/SMAA)"),
};

/** Rules that pick the annotation labels that fade out in the viewport */
UENUM()
enum class EUnrealCanvasAnnotationLabelFadeMode : uint8
{
	/** Labels never fade. */
	None       = 0,
	/** Labels fade when their annotation is far from the camera. */
	Distance   = 1 UMETA(DisplayName = "Far"),
	/** Labels fade when their annotation is small on screen. */
	ScreenSize = 2 UMETA(DisplayName = "Small on Screen"),
	/** Labels fade when their annotation is far or small on screen, by whichever fades more. */
	Both       = 3 UMETA(DisplayName = "Far or Small on Screen"),
};

UCLASS(Config = EditorPerProjectUserSettings, defaultconfig, meta = (DisplayName = "Unreal Canvas Spatial Annotations"))
class UUnrealCanvasSpatialAnnotationsSettings : public UDeveloperSettingsBackedByCVars
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	UPROPERTY(Config, EditAnywhere, Category = "Capture", meta = (DisplayName = "Capture Stage"))
	EUnrealCanvasAnnotationCaptureStage CaptureStage = EUnrealCanvasAnnotationCaptureStage::PostFinal;

	UPROPERTY(Config, EditAnywhere, Category = "3D Annotations", meta = (DisplayName = "Persist New Annotations To Level",
		ToolTip = "New annotations are saved with the level. Turn this off to make them scratch work that leaves no trace in the level: proxies are not saved, annotated and tagged actors keep neither the component nor its stencil state, and placing one no longer marks the level dirty. Only affects annotations created from now on; use Persist to Level to commit ones already placed."))
	bool bPersistNewAnnotationsToLevel = true;

	UPROPERTY(Config, EditAnywhere, Category = "3D Annotations", meta = (DisplayName = "Annotated Objects Always On Top",
		ToolTip = "Draw annotated objects through occluders. This also makes the matte ignore occlusion, so annotated geometry is painted over anything standing in front of it."))
	bool bAnnotatedAlwaysOnTop = false;

	/** Rule that picks the annotation labels that fade out in the viewport */
	UPROPERTY(Config, EditAnywhere, Category = "Labels", meta = (ConsoleVariable = "UnrealCanvas.Annotation.LabelFadeMode"))
	EUnrealCanvasAnnotationLabelFadeMode LabelFadeMode = EUnrealCanvasAnnotationLabelFadeMode::Both;

	/** Distance from the camera to an annotation's nearest point, beyond which its label starts to fade */
	UPROPERTY(Config, EditAnywhere, Category = "Labels", meta = (ConsoleVariable = "UnrealCanvas.Annotation.LabelFadeDistance", ClampMin = "0", Units = "cm"))
	float LabelFadeDistance = 10000.f;

	/** Distance past Label Fade Distance over which a label fades out. 0 hides it at once. */
	UPROPERTY(Config, EditAnywhere, Category = "Labels", meta = (ConsoleVariable = "UnrealCanvas.Annotation.LabelFadeDistanceFalloff", ClampMin = "0", Units = "cm"))
	float LabelFadeDistanceFalloff = 1000.f;

	/** Screen size of an annotation's bounds, as for mesh LODs, below which its label starts to fade */
	UPROPERTY(Config, EditAnywhere, Category = "Labels", meta = (ConsoleVariable = "UnrealCanvas.Annotation.LabelFadeScreenSize", ClampMin = "0", ClampMax = "1"))
	float LabelFadeScreenSize = 0.02f;

	/** Screen size below Label Fade Screen Size over which a label fades out. 0 hides it at once. */
	UPROPERTY(Config, EditAnywhere, Category = "Labels", meta = (ConsoleVariable = "UnrealCanvas.Annotation.LabelFadeScreenSizeFalloff", ClampMin = "0", ClampMax = "1"))
	float LabelFadeScreenSizeFalloff = 0.01f;

	/** Lowest opacity of a fading label's leader line and dot. The label box keeps fading to 0. */
	UPROPERTY(Config, EditAnywhere, Category = "Labels", meta = (ConsoleVariable = "UnrealCanvas.Annotation.LabelFadeMinOpacity", ClampMin = "0", ClampMax = "1"))
	float LabelFadeMinOpacity = 0.15f;
};
