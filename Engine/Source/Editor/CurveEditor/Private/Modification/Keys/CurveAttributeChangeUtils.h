// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Templates/UniquePtr.h"

class FCurveModel;
namespace UE::CurveEditor { struct FCurveAttributeChangeData; }
namespace UE::CurveEditor { struct FCurveAttributeChangeData_PerCurve; }
struct FCurveAttributes;
struct FCurveModelID;

namespace UE::CurveEditor::CurveAttributes
{
/**
 * Computes the delta change to get from InOriginal to InTarget.
 * 
 * @param InOriginal The original curve attributes.
 * @param InTarget The new curve attributes.
 */
FCurveAttributeChangeData_PerCurve Diff(const FCurveAttributes& InOriginal, const FCurveAttributes& InTarget);

/** Applies InDeltaChange to InCurves (redo). */
void ApplyChange(const TMap<FCurveModelID, TUniquePtr<FCurveModel>>& InCurves, const FCurveAttributeChangeData& InDeltaChange);
/** Reverts InDeltaChange from InCurves (undo). */
void RevertChange(const TMap<FCurveModelID, TUniquePtr<FCurveModel>>& InCurves, const FCurveAttributeChangeData& InDeltaChange);
}
