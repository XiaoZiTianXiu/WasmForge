// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Abstraction/TweenModelArray.h"

class FCurveEditor;

namespace UE::CurveEditorTools
{
/** Knows of the tween models used in curve editor. */
class FCurveEditorTweenModels : public TweeningUtilsEditor::FTweenModelArray
{
public:

	explicit FCurveEditorTweenModels(const TWeakPtr<FCurveEditor> InCurveEditor);
};
}

