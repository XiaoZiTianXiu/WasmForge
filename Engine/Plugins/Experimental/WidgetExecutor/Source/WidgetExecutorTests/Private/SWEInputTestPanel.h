// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class SButton;
class SScrollBox;
class SWEInputRecorder;

/** Targets for the Widget Executor input tests: plain and precise-click buttons, a scroll box and an input recorder. */
class SWEInputTestPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SWEInputTestPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	TSharedPtr<SButton> Button;
	int32 ButtonClickCount = 0;

	/** Clicks only when released over itself, so moving away while pressed cancels the click. */
	TSharedPtr<SButton> PreciseButton;
	int32 PreciseButtonClickCount = 0;

	/** Rows of buttons taller than the box, so there is room to scroll. */
	TSharedPtr<SScrollBox> ScrollBox;
	TSharedPtr<SButton> FirstRow;

	TSharedPtr<SWEInputRecorder> InputRecorder;

	/** A second recorder beside the first, to drop on. */
	TSharedPtr<SWEInputRecorder> DropRecorder;

	/** The last row of the scroll box, out of view until scrolled to. */
	TSharedPtr<SButton> LastRow;

	/** A button under a disabled ancestor, itself enabled. */
	TSharedPtr<SButton> ButtonInDisabledBox;

	/** A button whose right half another widget covers. */
	TSharedPtr<SButton> HalfCoveredButton;
};
