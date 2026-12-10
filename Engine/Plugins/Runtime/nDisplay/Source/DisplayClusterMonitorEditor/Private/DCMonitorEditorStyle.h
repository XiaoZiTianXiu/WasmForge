// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"


/**
 * Implements the visual style of the cluster monitor UI.
 */
class FDCMonitorEditorStyle : public FSlateStyleSet
{
private:

	/** Private singleton constructor */
	FDCMonitorEditorStyle();

	/** Private singleton destructor */
	virtual ~FDCMonitorEditorStyle() override;

public:

	/** Access the singleton instance for this style set */
	static FDCMonitorEditorStyle& Get();

private:

	/** Initializes internal data */
	void Initialize();
};
