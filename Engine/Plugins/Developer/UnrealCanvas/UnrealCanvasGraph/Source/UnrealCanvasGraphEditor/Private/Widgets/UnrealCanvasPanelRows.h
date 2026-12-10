// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateColor.h"
#include "Widgets/SWidget.h"

/**
 * The label/value line every Unreal Canvas read-out panel is made of.
 *
 * Shared rather than re-typed per panel because these rows are also the harness's read surface: the
 * VALUE carries the tag, not the row, so a query returns the fact and not a container it then has to
 * walk. Two panels with two slightly different row builders means two tagging conventions, and the
 * queries that drive the regression flows are written against exactly one.
 */
namespace UnrealCanvasPanelRows
{
	/**
	 * One line: a fixed-width subdued label, then the value.
	 *
	 * ValueColor unset means the default foreground -- passing one is how a row says "this value is a
	 * warning" without the caller building its own row.
	 */
	TSharedRef<SWidget> LabelValue(
		const FText& Label,
		TAttribute<FText> Value,
		const FName Tag,
		const TOptional<FSlateColor>& ValueColor = TOptional<FSlateColor>(),
		const FText& ToolTip = FText::GetEmpty(),
		float LabelWidth = 110.f);

	/**
	 * The same line, with a widget in the value slot instead of text.
	 *
	 * LabelValue is written in terms of this one, so a row holding a dropdown and a row holding a
	 * read-out are the same row -- same label width, same padding, same tagging convention. That
	 * matters more than it sounds: the moment editing arrived, the alternative was a second row
	 * builder, and a details panel whose editable and read-only rows do not line up looks broken
	 * before anyone has read a word of it.
	 *
	 * The tag goes on the passed-in widget, keeping the "tag the value, not the row" rule intact.
	 */
	TSharedRef<SWidget> LabelWidget(
		const FText& Label,
		TSharedRef<SWidget> Value,
		const FName Tag,
		const FText& ToolTip = FText::GetEmpty(),
		float LabelWidth = 110.f);

	/** A section heading with a rule under it. Sections are what make a long read-out scannable. */
	TSharedRef<SWidget> SectionHeader(const FText& Title, const FName Tag = NAME_None);
}
