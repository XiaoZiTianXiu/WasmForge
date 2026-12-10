// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"


class FDMXPixelMappingEditorStyle
	: public FSlateStyleSet
{
public:
	FDMXPixelMappingEditorStyle();

	virtual ~FDMXPixelMappingEditorStyle();

	/** @return The Slate style set for pixel mapping editor widgets */
	static const ISlateStyle& Get();
};
