// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CurveEditorTypes.h"

class FCurveEditor;
struct FCurveDrawParams;

namespace UE::CurveEditor
{
	class ICurveEditorCurveCachePool
	{
	public:
		/** Draws the cached curves. Called when all curves were drawn to the curve cache pool. */
		virtual void DrawCachedCurves(TWeakPtr<const FCurveEditor> WeakCurveEditor) = 0;
	};
}
