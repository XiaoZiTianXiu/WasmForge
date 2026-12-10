// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SWidget.h"
#include "Widgets/Input/SSpinBox.h"
#include "Framework/Application/SlateApplication.h"

/**
 * A widget that holds a widget that is to be refocused on completion
 */
template<typename T>
struct STemporarilyFocusedSpinBox : SSpinBox<T>
{
public:
	void Setup()
	{
		PreviousFocusedWidget = FSlateApplication::Get().GetKeyboardFocusedWidget();
	}

	void Refocus()
	{
		if (PreviousFocusedWidget.IsValid())
		{
			FSlateApplication::Get().SetKeyboardFocus(PreviousFocusedWidget.Pin());
		}
	}

private:
	TWeakPtr<SWidget> PreviousFocusedWidget;
};