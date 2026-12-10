// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

/** Style set of the 3D annotation editor UI */
class FUnrealCanvasSpatialAnnotationStyle : public FSlateStyleSet
{
public:
	/** Returns the style set, creating it on first use. */
	static FUnrealCanvasSpatialAnnotationStyle& Get();

	/** Destroys the style set. Call after unregistering it. */
	static void TearDown();

	FUnrealCanvasSpatialAnnotationStyle();
};
