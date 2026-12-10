// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "GenericPlatform/ICursor.h"
#include "Math/Vector2D.h"

#define UE_API DOODLESLATE_API

namespace UE::Doodle
{

struct FSlateToolContext;
struct FSlateToolPaintArgs;

/** Lists all the primitives that can be created from the area tool */
enum class ESlateAreaDrawToolType : uint8
{
	Rectangle,
	Ellipse,
	Triangle,
	Line,
	Arrow,
};

struct FSlateAreaDrawToolOptions
{
	/** Stroke opacity for primitives */
	float StrokeOpacity = 1.f;
	/** Fill opacity for primitives that support it */
	float FillOpacity = 0.f;
	/** For Arrow Only. Whether the arrow should be bidirectional */
	bool bBidirectional = false;
};

/**
 * Tool that is able to form a primitive based on a rectangle area (2 points).
 * For example this tool is able to make ellipses, rectangles, etc.
 */
struct FSlateAreaDrawTool
{
	UE_API explicit FSlateAreaDrawTool(ESlateAreaDrawToolType InPrimitiveType, FSlateAreaDrawToolOptions InOptions);
	UE_API void OnStart(const FSlateToolContext& InContext);
	UE_API void OnUpdate(const FSlateToolContext& InContext);
	UE_API void OnCommit(const FSlateToolContext& InContext);
	UE_API void OnEnd(const FSlateToolContext& InContext);
	UE_API int32 OnPaint(const FSlateToolPaintArgs& InArgs) const;
	UE_API EMouseCursor::Type OnCursorQuery() const;

private:
	/** The primitive type to draw */
	ESlateAreaDrawToolType Type = ESlateAreaDrawToolType::Rectangle;

	/** Additional draw options */
	FSlateAreaDrawToolOptions Options;

	/** Index to the added primitive */
	int32 Index = INDEX_NONE;

	/** Starting point of the tool. Set in OnStart */
	FVector2f StartPoint = FVector2f::ZeroVector;
};

} // UE::Doodle

#undef UE_API
