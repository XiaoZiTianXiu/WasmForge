// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Templates/SharedPointer.h"

class ISlateStyle;
class FSlateStyleSet;

#define UE_API LOGVISUALIZER_API

/**
 * Implements the visual style of LogVisualizer.
 */
class FLogVisualizerStyle
{
public:
	static void Initialize();
	static void Shutdown();
	UE_API static const ISlateStyle& Get();
	UE_API static FName GetStyleSetName();

private:
	static TSharedRef<FSlateStyleSet> Create();

	static TSharedPtr<FSlateStyleSet> StyleInstance;
};

#undef UE_API
