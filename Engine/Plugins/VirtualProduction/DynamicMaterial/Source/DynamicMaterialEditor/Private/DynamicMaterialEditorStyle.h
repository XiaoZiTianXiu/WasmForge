// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

class FName;
enum class EDMValueType : uint8;

class FDynamicMaterialEditorStyle final : public FSlateStyleSet
{
public:
	static FDynamicMaterialEditorStyle& Get()
	{
		static FDynamicMaterialEditorStyle Instance;
		return Instance;
	}

	FDynamicMaterialEditorStyle();
	virtual ~FDynamicMaterialEditorStyle() override;

private:
	void SetupGeneralStyles();
	void SetupStageStyles();
	void SetupLayerViewStyles();
	void SetupLayerViewItemHandleStyles();
	void SetupEffectsViewStyles();
	void SetupTextStyles();
	void SetupComponentIcons();
};
