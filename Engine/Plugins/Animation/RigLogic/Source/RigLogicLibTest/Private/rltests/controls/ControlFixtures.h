// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "riglogic/TypeDefs.h"
#include "riglogic/controls/Controls.h"

#include <cstddef>

struct ControlsFactory {
    static rl4::ControlsInputInstance::Factory getInstanceFactory(std::uint16_t guiControlCount,
                                                                  std::uint16_t rawControlCount,
                                                                  std::uint16_t psdControlCount,
                                                                  std::uint16_t mlControlCount,
                                                                  std::uint16_t rbfControlCount);
};
