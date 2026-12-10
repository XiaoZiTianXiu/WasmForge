// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AllCurvesGenericChangeBuilder.h"

#include "AppendPerCurveGenericChangeVisitor.h"
#include "Modification/Keys/Diff/ISingleCurveChangeVisitor.h"

namespace UE::CurveEditor
{
void FAllCurvesGenericChangeBuilder::ProcessChange(
	const FCurveModelID& InCurveModel, TFunctionRef<void(ISingleCurveChangeVisitor& InVisitor)> InProcessCallback
	)
{
	FAppendPerCurveGenericChangeVisitor Visitor(InCurveModel, CurveChangeData);
	InProcessCallback(Visitor);
}
}
