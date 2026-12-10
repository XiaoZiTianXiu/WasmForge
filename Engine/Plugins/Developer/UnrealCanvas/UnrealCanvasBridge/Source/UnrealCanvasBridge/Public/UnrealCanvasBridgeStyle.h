// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

/**
 * Slate style set for UnrealCanvasBridge editor icons.
 */
class FUnrealCanvasBridgeStyle final : public FSlateStyleSet
{
public:
	FUnrealCanvasBridgeStyle();
	virtual ~FUnrealCanvasBridgeStyle() override;

	static FUnrealCanvasBridgeStyle& Get();
};
