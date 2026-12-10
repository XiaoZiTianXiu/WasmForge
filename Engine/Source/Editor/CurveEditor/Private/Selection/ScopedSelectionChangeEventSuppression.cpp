// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Selection/ScopedSelectionChangeEventSuppression.h"

#include "CurveEditor.h"
#include "CurveEditorSelectionPrivate.h"

namespace UE::CurveEditor
{
FScopedSelectionChangeEventSuppression::FScopedSelectionChangeEventSuppression(const TSharedRef<FCurveEditor>& InCurveEditor)
	: WeakCurveEditor(InCurveEditor)
{
	KeySelection::FIncrementOnSelectionChangedSuppressionCount(InCurveEditor->Selection);
}

FScopedSelectionChangeEventSuppression::~FScopedSelectionChangeEventSuppression()
{
	if (const TSharedPtr<FCurveEditor> CurveEditorPin = WeakCurveEditor.Pin())
	{
		KeySelection::FDecrementOnSelectionChangedSuppressionCount(CurveEditorPin->Selection);
	}
}
}
