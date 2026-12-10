// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DetailCategoryBuilder.h"



class FMetaHumanMediaSourceCustomization
{

protected:

	void Setup(IDetailLayoutBuilder& InDetailBuilder, bool bInIsVideo);

	TSharedPtr<class SMetaHumanMediaSourceWidget> MediaSource;
	TSharedPtr<class SEditableTextBox> SubjectName;

	FTextBlockStyle ButtonTextStyle;

	void AddRow(IDetailCategoryBuilder& InCategoryBuilder, FText InText, TSharedPtr<SWidget> InWidget, bool bInIsAdvanced = false, FText InToolTip = FText());
	FText ValidateSubjectName() const;
};
