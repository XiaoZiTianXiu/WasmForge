// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "rltests/controls/ControlFixtures.h"

#include "riglogic/controls/instances/StandardControlsInputInstance.h"

#include <cstddef>

rl4::ControlsInputInstance::Factory ControlsFactory::getInstanceFactory(std::uint16_t guiControlCount,
                                                                        std::uint16_t rawControlCount,
                                                                        std::uint16_t psdControlCount,
                                                                        std::uint16_t mlControlCount,
                                                                        std::uint16_t rbfControlCount) {
    return [=](rl4::ConstArrayView<rl4::ControlInitializer> initialValues, rl4::MemoryResource* memRes) {
        return pma::UniqueInstance<rl4::StandardControlsInputInstance, rl4::ControlsInputInstance>::with(memRes)
            .create(guiControlCount, rawControlCount, psdControlCount, mlControlCount, rbfControlCount, initialValues, memRes);
    };
}
