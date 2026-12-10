// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tools/LegacyEdModeWidgetHelpers.h"
#include "Tools/Modes.h"
#include "WidgetEditorToolPaletteMode.generated.h"

class SBorder;

UCLASS(Transient)
class UWidgetEditorToolPaletteMode : public UBaseLegacyWidgetEdMode
{
	GENERATED_BODY()

public:

	const static FEditorModeID Id;

protected:

	UWidgetEditorToolPaletteMode();

	void Enter() override;

	bool UsesToolkits() const override; 
	void CreateToolkit() override;
	
	virtual bool RequiresLegacyViewportInteractions() const override { return false; }

};
