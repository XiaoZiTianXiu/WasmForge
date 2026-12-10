// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EaseCurveLibraryFactory.h"
#include "EaseCurveTool.h"
#include "Widgets/SCompoundWidget.h"

namespace UE::EaseCurveTool
{

/** A combo box widget for editing the preset library of an Ease Curve Tool instance */
class SEaseCurveLibraryComboBox : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEaseCurveLibraryComboBox)
		: _Host(EEaseCurveToolHost::Sidebar)
	{}
		SLATE_ARGUMENT(EEaseCurveToolHost, Host)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FEaseCurveTool>& InTool);

protected:
	FString GetSelectedPath() const;
	void HandleLibrarySelected(const FAssetData& InAssetData);

	EVisibility GetOpenTabButtonVisibility() const;
	FReply OpenEaseCurveToolTab();

	TWeakPtr<FEaseCurveTool> WeakTool;

	/** The host of the tool widget this sits in, or the default for a menu that shows this on its own.
	 * The widget the tool tab shows never offers the tab button. */
	EEaseCurveToolHost Host = EEaseCurveToolHost::Sidebar;

	TStrongObjectPtr<UEaseCurveLibraryFactory> PresetLibraryFactory;
};

} // namespace UE::EaseCurveTool
