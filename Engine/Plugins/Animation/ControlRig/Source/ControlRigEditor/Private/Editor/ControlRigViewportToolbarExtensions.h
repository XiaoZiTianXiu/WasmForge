// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointerFwd.h"
#include "UObject/NameTypes.h"

class FUICommandList;

namespace UE::ControlRig
{

void PopulateControlRigViewportToolbarTransformSubmenu(const FName InMenuName);
void PopulateControlRigViewportToolbarShowSubmenu(const FName InMenuName);

void RemoveControlRigViewportToolbarExtensions();

} // namespace UE::ControlRig
