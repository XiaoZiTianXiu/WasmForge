// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ILoreSourceControlConflictResolutionController.h"

namespace LoreSourceControlConflictResolutionDummyController
{

/** Creates a dummy ILoreSourceControlConflictResolution controller */
TSharedPtr<ILoreSourceControlConflictResolutionController> Get();

}
