// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CurveDataAbstraction.h"
#include "CurveEditorTypes.h"
#include "TweenModel.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Misc/Attribute.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

#define UE_API TWEENINGUTILSEDITOR_API

class FCurveEditor;

namespace UE::TweeningUtilsEditor
{

/**
 * Blends the target curves toward their buffered counterparts (see FCurveEditor's buffered curves).
 *
 * Target selection follows the usual context-aware intent: if the user has keys selected, only those keys are blended;
 * otherwise every key of every edited (drawn) curve is blended. The slider weight is signed - a positive value blends
 * toward the buffered curve (1 == fully matching it), a negative value blends away from it (exaggerating the difference
 * from the buffer). Matching of buffered curve <-> target curve is handled by FCurveEditor::BlendBufferedCurves.
 *
 * Like the other "complex" tween models, this needs state the generic TweenRange template can't carry (here: the target
 * key set and a snapshot of their pre-drag values so each slider update blends relative to the original), so it is a
 * dedicated model rather than a registered TweenRange function.
 */
class FCurveBufferTweenModel : public FTweenModel, public FNoncopyable
{
public:

	UE_API explicit FCurveBufferTweenModel(TAttribute<TWeakPtr<FCurveEditor>> InWeakCurveEditor);

	//~ Begin FTweenModel Interface
	UE_API virtual void StartBlendOperation() override;
	UE_API virtual void StopBlendOperation() override;
	UE_API virtual void BlendValues(float InNormalizedValue) override;
	//~ End FTweenModel Interface

	/** @return Whether it's worth attempting a blend: curves are selected or drawn, and something has ever been buffered */
	UE_API bool HasBlendTarget() const;

	/** @return Whether the most recent BlendValues call actually matched a buffered curve and applied it. Only meaningful after BlendValues has run. */
	UE_API bool DidBlend() const;

private:

	/** The curve editor whose curves are blended. */
	const TAttribute<TWeakPtr<FCurveEditor>> WeakCurveEditor;

	/** The curves to blend toward their buffers, determined in StartBlendOperation. */
	TSet<FCurveModelID> TargetCurves;
	/** Per-curve keys to blend. A curve missing here is blended over all of its keys (the "no selection" case). */
	TMap<FCurveModelID, TArray<FKeyHandle>> KeysToBlend;

	/** Snapshot of the affected keys' positions before the drag, so each BlendValues blends relative to the original. */
	struct FCurveSnapshot
	{
		TArray<FKeyHandle> Handles;
		TArray<FKeyPosition> Positions;
	};
	TMap<FCurveModelID, FCurveSnapshot> OriginalKeyState;

	/** Set by BlendValues to BlendBufferedCurves' real result. */
	bool bLastBlendApplied = false;
};

} // namespace UE::TweeningUtilsEditor

#undef UE_API
