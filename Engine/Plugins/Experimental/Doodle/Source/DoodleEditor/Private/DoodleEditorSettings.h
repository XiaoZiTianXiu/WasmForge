// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Color/DoodleEditorColor.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Curves/CurveBase.h"
#include "Curves/CurveFloat.h"
#include "Delegates/Delegate.h"
#include "Engine/DeveloperSettings.h"
#include "Misc/DoodleEditorCaptureFunctions.h"
#include "Tools/DoodleSlatePressureCurve.h"
#include "Tools/DoodleSlateToolSettings.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UnrealType.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "DoodleEditorSettings.generated.h"

namespace UE::Doodle
{

class IEditorContext;

UCLASS(config=EditorPerProjectUserSettings, DisplayName="Doodle Editor")
class UDoodleEditorSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Max number of colors to have in the Color Bar. Does not include the custom color */
	static constexpr int32 MaxColorNum = 7;

	UDoodleEditorSettings();

	/** Options to capture the scene with for sharing */
	FCaptureSceneOptions GetCaptureSceneOptions() const;

	const FString& GetCaptureAssetOutputPath() const
	{
		return CaptureAssetOutputPath.Path;
	}

	const FString& GetCapturePngOutputPath() const
	{
		return CapturePngOutputPath.Path;
	}

	TConstArrayView<FDoodleEditorColor> GetColors() const
	{
		return Colors;
	}

	const FDoodleSlateToolSettings& GetLastToolSettings() const
	{
		return LastToolSettings;
	}

	void SetLastToolSettings(const FDoodleSlateToolSettings& InToolSettings);

	/** Returns the mode the user last switched to in hosts of the same kind as the given one, or None */
	FName GetLastModeName(const IEditorContext& InContext) const;

	/** Saves the mode the user switched to in the given host */
	void SetLastModeName(const IEditorContext& InContext, FName InModeName);

	/** Curves the strokes follow for stylus pressure */
	FSlatePressureCurves GetPressureCurves() const;

	/** Called when a curve for stylus pressure changes */
	FSimpleMulticastDelegate::RegistrationType& OnPressureCurvesChanged()
	{
		return PressureCurvesChangedDelegate;
	}

	//~ Begin UObject
	virtual void PostInitProperties() override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& InPropertyChangedEvent) override;
	//~ End UObject

private:
	/** Ensures that color array always has at most MaxColorNum entries */
	void ClampColorCount();

	/** Listens to edits of the curve assets the pressure curves point to */
	void BindExternalPressureCurves();

	/** Called when a curve asset a pressure curve points to changes */
	void OnExternalPressureCurveUpdated(UCurveBase* InCurve, EPropertyChangeType::Type InChangeType);

	/** Directory the save dialog for Texture2D assets starts in. If left empty, starts in the last directory an asset was created in */
	UPROPERTY(Config, EditAnywhere, Category="Capture Settings", meta=(ContentDir, DisplayPriority=2))
	FDirectoryPath CaptureAssetOutputPath;

	/** Relative directory to output the PNGs to. If left empty, will default to the /Saved/Doodles/ directory */
	UPROPERTY(Config, EditAnywhere, DisplayName="Capture PNG Output Path", Category="Capture Settings", meta=(DisplayPriority=2))
	FDirectoryPath CapturePngOutputPath;

	/** Preset colors to show in the color bar */
	UPROPERTY(Config, EditAnywhere, Category="Color Settings", meta=(EditFixedSize))
	TArray<FDoodleEditorColor> Colors;

	/** Whether to include the capture context with the doodle drawing composited on top, or only include the doodle drawing */
	UPROPERTY(Config, EditAnywhere, Category="Capture Settings", meta=(DisplayPriority=1))
	bool bIncludeContextInCapture = true;

	/** Tool settings a canvas was last left with. */
	UPROPERTY(Config, VisibleAnywhere, Category="Tool Settings")
	FDoodleSlateToolSettings LastToolSettings;

	/** Mode the user last switched to in each kind of host. The key is the description of the host. */
	UPROPERTY(Config)
	TMap<FString, FName> LastModeNames;

	/** Multiple of the brush size at each stylus pressure, from 0 (lightest) to 1 (hardest). It is kept between 0.1 and 10. */
	UPROPERTY(Config, EditAnywhere, DisplayName="Brush Size", Category="Stylus Settings", meta=(XAxisName="Pressure", YAxisName="Size"))
	FRuntimeFloatCurve BrushSizePressureCurve;

	/** Multiple of the eraser size at each stylus pressure, from 0 (lightest) to 1 (hardest). It is kept between 0.1 and 10. */
	UPROPERTY(Config, EditAnywhere, DisplayName="Eraser Size", Category="Stylus Settings", meta=(XAxisName="Pressure", YAxisName="Size"))
	FRuntimeFloatCurve EraserSizePressureCurve;

	/** Delegate that OnPressureCurvesChanged returns */
	FSimpleMulticastDelegate PressureCurvesChangedDelegate;

	/** Curve assets BindExternalPressureCurves listens to */
	TArray<TWeakObjectPtr<UCurveBase>> BoundExternalPressureCurves;
};

} // UE::Doodle
