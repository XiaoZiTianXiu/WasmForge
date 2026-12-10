// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/SCompoundWidget.h"

class SButton;
class SCheckBox;
class SEditableTextBox;
class SImage;
class SSearchBox;
class SSlider;
class STextBlock;

/** One of each common widget, for the Widget Executor tests to act on. */
class SWETestPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SWETestPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	TSharedPtr<SButton> Button;
	int32 ButtonClickCount = 0;

	TSharedPtr<SButton> SecondButton;
	int32 SecondButtonClickCount = 0;

	/** Disabled, to exercise the disabled refusal. */
	TSharedPtr<SButton> DisabledButton;
	int32 DisabledButtonClickCount = 0;

	TSharedPtr<SEditableTextBox> TextBox;
	TSharedPtr<SSearchBox> SearchBox;
	TSharedPtr<SCheckBox> CheckBox;

	TSharedPtr<SComboBox<TSharedPtr<FString>>> ComboBox;
	TArray<TSharedPtr<FString>> ComboOptions;
	TSharedPtr<FString> SelectedComboOption;

	TSharedPtr<SSlider> Slider;
	float SliderValue = 0.0f;

	/** Reveals its text field only once focused, like the UMG spin box. */
	TSharedPtr<SSpinBox<float>> SpinBox;
	float SpinBoxValue = 100.0f;

	TSharedPtr<STextBlock> StaticLabel;

	/** A button whose content is an image, so a click lands on the image and bubbles up to the button. */
	TSharedPtr<SButton> ImageButton;
	TSharedPtr<SImage> ButtonImage;
	int32 ImageButtonClickCount = 0;
};
