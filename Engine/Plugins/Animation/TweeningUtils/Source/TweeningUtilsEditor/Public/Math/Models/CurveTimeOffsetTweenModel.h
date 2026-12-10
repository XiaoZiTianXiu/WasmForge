// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CurveDataAbstraction.h"
#include "IBufferedCurveModel.h"
#include "TweenModel.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Math/ContiguousKeyMapping.h"
#include "Misc/Attribute.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

#define UE_API TWEENINGUTILSEDITOR_API

class FCurveEditor;

namespace UE::TweeningUtilsEditor
{
/**
 * Recomputes all keys output values such that the curve is effectively shifted to left and right without modifying the keys' input values.
 *
 * The tangents are shifted along with the values, so this model must not be wrapped in TTangentFlatteningTweenProxy:
 * that proxy squishes tangents by how much the selection was squished vertically, which would undo the shift.
 * @see TEditorTweenModelNoTangentFlattening
 */
class FCurveTimeOffsetTweenModel : public FTweenModel, public FNoncopyable
{
public:

	UE_API explicit FCurveTimeOffsetTweenModel(TAttribute<TWeakPtr<FCurveEditor>> InWeakCurveEditor);
	
	//~ Begin FTweenModel Interface
	UE_API virtual void StartBlendOperation() override;
	UE_API virtual void StopBlendOperation() override;
	UE_API virtual void BlendValues(float InNormalizedValue) override;
	//~ Begin FTweenModel Interface

	/** @return Whether StartBlendOperation found keys to blend */
	UE_API bool HasBlendTarget() const;

protected:
	
	/** The curve editor on which to tween the curves. */
	const TAttribute<TWeakPtr<FCurveEditor>> WeakCurveEditor;

	/** Created in StartBlendOperation and used for the entirety of the blend operation. */
	FContiguousKeyMapping ContiguousKeySelection;

	/** The state of the curves before they were blended. Created in StartBlendOperation. Used to evaluate original curve value during time shift. */
	TMap<FCurveModelID, TUniquePtr<IBufferedCurveModel>> OriginalBlendedCurves;

	/**
	 * The key attributes as they were before the blend. Created in StartBlendOperation.
	 * There is one entry per key of the curve, so it can be indexed with FContiguousKeys::Indices. Auto computed tangents
	 * are excluded so the entries remain valid input for FCurveModel::SetKeyAttributes.
	 */
	TMap<FCurveModelID, TArray<FKeyAttributes>> OriginalKeyAttributes;

private:

	/**
	 * Recomputes the blended keys' tangents from the original curve's slope at the shifted time.
	 * Without this only the key values would follow the shift, so a curve would only keep its shape if every frame was keyed.
	 */
	void OffsetTangents(const FCurveEditor& InCurveEditor, double InBlendValue);
};
}

#undef UE_API
