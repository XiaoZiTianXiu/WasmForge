// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SelectionDeltaChange.h"
#include "Modification/CurveEditorCommandChange.h"

namespace UE::CurveEditor
{
/** Changes that changes the curve editor's selection. */
class FSelectionChangeCommand : public FCurveEditorCommandChange
{
public:

	explicit FSelectionChangeCommand(TSharedPtr<FCurveEditor> InCurveEditor, FSelectionDeltaChange InDeltaChange)
		: FCurveEditorCommandChange(MoveTemp(InCurveEditor))
		, DeltaChange([InDeltaChange = MoveTemp(InDeltaChange)]() mutable { InDeltaChange.Shrink(); return InDeltaChange; }())
	{}
	
	//~ Begin FChange Interface
	virtual void Apply(UObject* Object) override;
	virtual void Revert(UObject* Object) override;
	virtual SIZE_T GetSize() const override;
	virtual FString ToString() const override;
	//~ End FChange Interface

private:

	/** The change made to the selection. */
	const FSelectionDeltaChange DeltaChange;
};
}

