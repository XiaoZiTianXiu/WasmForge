// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Widgets/SCompoundWidget.h"

template <typename OptionType> class SComboBox;

///////////////////////////////////////////////////////////////////////////////////////////////////
class SNPWindow;

class SNPToolbar : public SCompoundWidget
{
public:
	/** Default constructor. */
	SNPToolbar();

	/** Virtual destructor. */
	virtual ~SNPToolbar();

	SLATE_BEGIN_ARGS(SNPToolbar) {}
	SLATE_END_ARGS()

	/**
	 * Construct this widget
	 *
	 * @param	InArgs	The declaration data for this widget
	 */
	void Construct(const FArguments& InArgs, TSharedPtr<SNPWindow> InProfilerWindow);

private:
	TSharedPtr<SNPWindow> ParentWindow;

	TSharedRef<SWidget> OnGetOptionsMenu();

	TSharedPtr<SComboBox<TSharedPtr<int32>>> PIESessionComboBox;

};
