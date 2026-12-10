// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

/**
 * Slate style set that defines all the styles for the monitor UI
 */
class TIMEDDATAMONITOREDITOR_API FTimedDataMonitorEditorStyle : public FSlateStyleSet
{
public:
	/** Access the singleton instance for this style set */
	static FTimedDataMonitorEditorStyle& Get();

	static const FName NAME_TimecodeBrush;
	static const FName NAME_PlatformTimeBrush;
	static const FName NAME_NoEvaluationBrush;

private:
	FTimedDataMonitorEditorStyle();
	~FTimedDataMonitorEditorStyle();
};
