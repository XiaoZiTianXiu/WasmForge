// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Fonts/SlateFontInfo.h"
#include "Internationalization/Text.h"
#include "Misc/Attribute.h"
#include "Styling/SlateTypes.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

struct FSlateBrush;

namespace UE::ControlRigEditor
{
/**
 * A text label that behaves like a hyperlink: transparent normally, tinted on hover, with a pointing-hand cursor, and
 * firing OnClicked when left-clicked. The click action is left to the caller (this widget only owns the interaction).
 */
class SClickableLabel : public SCompoundWidget
{
public:

	SLATE_BEGIN_ARGS(SClickableLabel) {}
		/** The text to display. */
		SLATE_ATTRIBUTE(FText, Text)
		/** Font for the text; defaults to the standard text style when unset. */
		SLATE_ATTRIBUTE(FSlateFontInfo, Font)
		/** What to do with text that does not fit the allotted space; unset clips it. */
		SLATE_ARGUMENT(TOptional<ETextOverflowPolicy>, OverflowPolicy)
		/** Invoked when the label is left-clicked. */
		SLATE_EVENT(FSimpleDelegate, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:

	/** Invoked when the label is left-clicked. */
	FSimpleDelegate OnClicked;

	/** Transparent when idle, a hover tint while hovered. */
	const FSlateBrush* GetBorderBrush() const;

	/** Fires OnClicked on a left click. */
	FReply OnLabelMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent);
};
}
