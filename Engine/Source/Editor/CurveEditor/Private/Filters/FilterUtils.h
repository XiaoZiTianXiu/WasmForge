// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Logging/LogMacros.h"
#include "Templates/SharedPointerFwd.h"

// Module-internal log category for Curve Editor filters
DECLARE_LOG_CATEGORY_EXTERN(LogCurveEditorFilter, Log, All);

class FCurveEditor;
class UCurveEditorFilterBase;

struct FCurveModelID;
struct FKeyHandleSet;

namespace UE::CurveEditor::FilterUtils
{
	/** Applies the filter to the entire user selection. */
	void ApplyFilter(const TSharedRef<FCurveEditor>& InCurveEditor, UCurveEditorFilterBase& InFilter);
	
	/** Applies the filter to the supplied keys. */
	void ApplyFilter(
		const TSharedRef<FCurveEditor>& InCurveEditor,
		UCurveEditorFilterBase& InFilter,
		const TMap<FCurveModelID, FKeyHandleSet>& InSelectedKeys,
		bool bResetSelection
		);
}
