// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Filters/CurveEditorSmartSnapFilter.h"

#include "Misc/SmartSnap.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CurveEditorSmartSnapFilter)

void UCurveEditorSmartSnapFilter::ApplyFilter_Impl(
	TSharedRef<FCurveEditor> InCurveEditor,
	const TMap<FCurveModelID, FKeyHandleSet>& InKeysToOperateOn, TMap<FCurveModelID, FKeyHandleSet>& OutKeysToSelect
	)
{
	UE::CurveEditor::EnumerateSmartSnappableKeys(*InCurveEditor, InKeysToOperateOn, OutKeysToSelect,
		[&OutKeysToSelect](const FCurveModelID& CurveModelId, FCurveModel& CurveModel, const UE::CurveEditor::FSmartSnapResult& SnapResult)
		{
			ApplySmartSnap(CurveModel, SnapResult);
		});
}

bool UCurveEditorSmartSnapFilter::CanApplyFilter_Impl(TSharedRef<FCurveEditor> InCurveEditor)
{
	return UE::CurveEditor::CanSmartSnapSelection(InCurveEditor->GetSelection()) || InCurveEditor->GetCurves().Num() > 0;
}
