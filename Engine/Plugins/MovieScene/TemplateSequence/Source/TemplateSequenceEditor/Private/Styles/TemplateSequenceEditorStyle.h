// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

/**
 * Implements the visual style of the template sequence editor.
 */
class FTemplateSequenceEditorStyle final : public FSlateStyleSet
{
public:
	
	FTemplateSequenceEditorStyle();
	virtual ~FTemplateSequenceEditorStyle();

	static TSharedRef<FTemplateSequenceEditorStyle> Get();

private:

	static TSharedPtr<FTemplateSequenceEditorStyle> Singleton;
};

#undef IMAGE_BRUSH
