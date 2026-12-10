// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SScrollBox.h"

#include "SSlateInspectorToolsetInputRecorder.h"

/**
 * A widget panel containing one of each common widget type.
 * Used by SlateInspectorToolset automation tests to exercise snapshot, observer,
 * and input simulation tools against known widgets.
 */
class SSlateInspectorToolsetTestPanel : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SSlateInspectorToolsetTestPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	// Button
	int32 ButtonClickCount = 0;
	int32 SecondButtonClickCount = 0;
	int32 PreciseButtonClickCount = 0;

	// Text input
	TSharedPtr<SEditableTextBox> TextBox;
	TSharedPtr<SMultiLineEditableTextBox> MultiLineTextBox;
	TSharedPtr<SSearchBox> SearchBox;

	// Toggle
	TSharedPtr<SCheckBox> CheckBox;

	// Combobox
	TSharedPtr<SComboBox<TSharedPtr<FString>>> ComboBox;
	TArray<TSharedPtr<FString>> ComboOptions;
	TSharedPtr<FString> SelectedComboOption;

	// Slider / SpinBox
	TSharedPtr<SSlider> Slider;
	float SliderValue = 0.0f;
	TSharedPtr<SSpinBox<float>> SpinBox;
	float SpinBoxValue = 0.0f;

	// Scroll box: "Row N" buttons (1-based), more than fit inside the viewport
	static constexpr int32 RowCount = 30;
	static constexpr float ScrollBoxHeight = 120.0f;

	// Input recorder: a bordered square to the right of the scroll box
	static constexpr float InputRecorderSize = 80.0f;

	/** The "Test Button" whose clicks ButtonClickCount counts; exposed so tests can read its pressed state. */
	TSharedPtr<SButton> GetTestButton() const;
	/** The "Precise Button", which handles a press without capturing the mouse, so tests can check who holds capture. */
	TSharedPtr<SButton> GetPreciseButton() const;
	TSharedPtr<SScrollBox> GetScrollBox() const;
	TSharedPtr<SSlateInspectorToolsetInputRecorder> GetInputRecorder() const;

private:

	TSharedPtr<SButton> TestButton;
	TSharedPtr<SButton> PreciseButton;
	TSharedPtr<SScrollBox> ScrollBox;
	TSharedPtr<SSlateInspectorToolsetInputRecorder> InputRecorder;
};
