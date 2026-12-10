// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CurveEditor.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

#define UE_API CURVEEDITOR_API

class FCurveEditor;
// Forward Declare
class FText;
class IPropertyRowGenerator;
class SWidget;

/**
 * Inline details panel that lets you edit the Time and Value of a generic FCurveEditor Key
 */
class SCurveKeyDetailPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCurveKeyDetailPanel)
	{}
		/** Changes whenever a curve that holds a selected key changes. */
		SLATE_ATTRIBUTE(uint32, KeyDataSerialNumber)

	SLATE_END_ARGS()

	UE_API void Construct(const FArguments& InArgs, TSharedRef<FCurveEditor> InCurveEditor);
	TSharedPtr<IPropertyRowGenerator> GetPropertyRowGenerator() const { return PropertyRowGenerator; }

private:
	UE_API void PropertyRowsRefreshed();
	UE_API void ConstructChildLayout(
		const TSharedRef<SWidget>& TimeWidget,
		const TSharedRef<SWidget>& ValueWidget);

private:
	TSharedPtr<IPropertyRowGenerator> PropertyRowGenerator;

	/** The curve editor that displays this widget */
	TWeakPtr<FCurveEditor> WeakCurveEditor;

	TAttribute<uint32> KeyDataSerialNumber;
};

#undef UE_API
