// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CurveViewRebuildListener.h"

#include "CurveEditor.h"
#include "SCurveEditorPanel.h"

namespace UE::CurveEditorTools
{
FCurveViewRebuildListener::FCurveViewRebuildListener(const TSharedRef<FCurveEditor>& InCurveEditor)
	: WeakCurveEditor(InCurveEditor)
{
	const TSharedPtr<SCurveEditorPanel> Panel = InCurveEditor->GetPanel();
	if (ensure(Panel))
	{
		Panel->OnPostRebuildCurveViews().AddRaw(this, &FCurveViewRebuildListener::BroadcastOnCurveModified);
	}
}

FCurveViewRebuildListener::~FCurveViewRebuildListener()
{
	const TSharedPtr<FCurveEditor> CurveEditorPin = WeakCurveEditor.Pin();
	const TSharedPtr<SCurveEditorPanel> Panel = CurveEditorPin ? CurveEditorPin->GetPanel() : nullptr;
	if (Panel)
	{
		Panel->OnPostRebuildCurveViews().RemoveAll(this);
	}
}
}
