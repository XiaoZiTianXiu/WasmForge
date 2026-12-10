// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Color.h"
#include "Primitives/DoodleBrushStyle.h"
#include "Tools/DoodleSlateTool.h"
#include "DoodleSlateToolSettings.generated.h"

#define UE_API DOODLESLATE_API

namespace UE::Doodle
{

struct FSlatePressureCurves;

/** Every tool a slate canvas can be set to */
UENUM()
enum class EDoodleSlateToolType : uint8
{
	Select,
	FreeDraw,
	Lasso,
	Line,
	Arrow,
	Ellipse,
	Rectangle,
	Triangle,
	Eraser,
};

/** Brush and eraser sizes to pick from. See GetBrushSize for the size each stands for. */
UENUM()
enum class EDoodleSlateBrushSize : uint8
{
	Small,
	Medium,
	Large,
};

/** Size of the EDoodleSlateBrushSize::Small brush in view box space */
inline constexpr float BrushSizeSmall = 5.f;

/** Size of the EDoodleSlateBrushSize::Medium brush in view box space */
inline constexpr float BrushSizeMedium = 15.f;

/** Size of the EDoodleSlateBrushSize::Large brush in view box space */
inline constexpr float BrushSizeLarge = 30.f;

/** Which tool a slate canvas draws with and the brush it draws with, which can be saved and restored as a whole */
USTRUCT()
struct FDoodleSlateToolSettings
{
	GENERATED_BODY()

	/** Tool to draw with */
	UPROPERTY(EditAnywhere, Category="Tool")
	EDoodleSlateToolType ToolType = EDoodleSlateToolType::FreeDraw;

	/** Size of the brush the tool draws with */
	UPROPERTY(EditAnywhere, Category="Brush")
	EDoodleSlateBrushSize BrushSize = EDoodleSlateBrushSize::Medium;

	/** Color of the brush the tool draws with */
	UPROPERTY(EditAnywhere, Category="Brush")
	FLinearColor BrushColor = FLinearColor::White;

	/** Size of the eraser. Separate from the brush size. */
	UPROPERTY(EditAnywhere, Category="Eraser")
	EDoodleSlateBrushSize EraserSize = EDoodleSlateBrushSize::Medium;

	/** How much one eraser stroke erases at most */
	UPROPERTY(EditAnywhere, Category="Eraser", meta=(ClampMin=0, ClampMax=1))
	float EraserOpacity = 1.f;

	/** Fraction of the eraser's radius that erases at full opacity. Past it, the opacity fades to nothing at the edge. */
	UPROPERTY(EditAnywhere, Category="Eraser", meta=(ClampMin=0, ClampMax=1))
	float EraserHardness = 1.f;

	/** Stroke opacity for the primitives the draw tools make */
	UPROPERTY(EditAnywhere, Category="Tool", meta=(ClampMin=0, ClampMax=1))
	float StrokeOpacity = 1.f;

	/** Fill opacity for the primitives that support one */
	UPROPERTY(EditAnywhere, Category="Tool", meta=(ClampMin=0, ClampMax=1))
	float FillOpacity = 0.25f;

	/** For the arrow tool only. Whether the arrow is bidirectional. */
	UPROPERTY(EditAnywhere, Category="Tool")
	bool bBidirectionalArrow = false;
};

/** Makes the tool the given settings draw with. Its strokes follow the given curves for stylus pressure. */
UE_API FSlateTool MakeSlateTool(const FDoodleSlateToolSettings& InSettings, const FSlatePressureCurves& InPressureCurves);

/** Makes the brush style the tool of the given settings draws with */
UE_API FBrushStyle MakeBrushStyle(const FDoodleSlateToolSettings& InSettings);

} // UE::Doodle

#undef UE_API
