// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Fonts/SlateFontInfo.h"
#include "Styling/AppStyle.h"
#include "UserInterface/PropertyEditor/PropertyEditorConstants.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class FPropertyEditor;

class SPropertyEditor : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPropertyEditor)
		: _Font(FAppStyle::GetFontStyle(PropertyEditorConstants::PropertyFontStyle))
	{}
		SLATE_ATTRIBUTE(FSlateFontInfo, Font)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FPropertyEditor>& InPropertyEditor);
	void GetDesiredWidth(float& OutMinDesiredWidth, float& OutMaxDesiredWidth) const;

private:
	bool ShouldShowValue(const TSharedRef<FPropertyEditor>& InPropertyEditor) const;

private:
	TSharedPtr<FPropertyEditor> PropertyEditor;
};
