// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Containers/Map.h"
#include "CurveEditorSelection.h"
#include "Templates/SharedPointerFwd.h"

struct FCurveModelID;
struct FCurveEditorSelection;
class FCurveEditor;

namespace UE::CurveEditor
{
enum class ECleanseResult : uint8 { NoStaleKeys, HadStaleKeys };

struct FCurveKeyData;
	
/** Removes all curve models and keys from InSelection that do not exist in InCurveEditor. */
ECleanseResult CleanseSelection(const TSharedRef<FCurveEditor>& InCurveEditor, FCurveEditorSelection& InSelection);

/** Overload that will only remove 1. those FKeyHandles belonging to curves in InOnlyTheseCurves, 2. the curves in InOnlyTheseCurves. */
ECleanseResult CleanseSelection(const TSharedRef<FCurveEditor>& InCurveEditor, FCurveEditorSelection& InSelection,
	TConstArrayView<FCurveModelID> InOnlyTheseCurves
	);

/**
 * Transfers selection from each still-selected removed key to a live key now at the same (curve, time) within a
 * half-tick. Must run BEFORE CleanseSelection, which would otherwise evict the removed handles first.
 */
void RetargetSelectionToLiveKeysAtSameTime(
	const TSharedRef<FCurveEditor>& InCurveEditor, FCurveEditorSelection& InSelection,
	const FCurveModelID& InModelId, const FCurveKeyData& InRemovedKeys
	);

/** Returns the explicit key selection, or keys after the current scrub time if nothing is selected. */
TMap<FCurveModelID, FKeyHandleSet> ResolveSelectedOrRelativeKeys(const FCurveEditor& InCurveEditor);

}
