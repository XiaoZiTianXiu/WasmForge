// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Abstraction/TweenModelArray.h"
#include "Templates/SharedPointerFwd.h"
#include "UObject/NameTypes.h"

class ISequencer;
class FControlRigEditMode;
class FCurveEditor;
template<typename ObjectType>class TAttribute;

namespace UE::ControlRigEditor
{
/** The host identifier FControlRigTweenModels passes to FTweenModelRegistry for the Control Rig edit mode's own toolbar. */
inline FName GetControlRigTweenToolbarHostId()
{
	return FName("ControlRigEditMode");
}

/** Knows of the tween models used in control rig. */
class FControlRigTweenModels : public TweeningUtilsEditor::FTweenModelArray
{
public:

	explicit FControlRigTweenModels(const TAttribute<TWeakPtr<ISequencer>>& InSequencerAttr, const TSharedRef<FControlRigEditMode>& InOwningEditMode);
};
}