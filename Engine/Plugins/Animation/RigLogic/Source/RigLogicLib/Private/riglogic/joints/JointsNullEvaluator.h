// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "riglogic/joints/JointsEvaluator.h"
#include "riglogic/joints/JointsNullOutputInstance.h"

#include <cstdint>

namespace rl4 {

class ControlsInputInstance;

class JointsNullEvaluator : public JointsEvaluator {
public:
    JointsOutputInstance::Pointer createInstance(MemoryResource* instanceMemRes) const override;
    std::uint32_t getJointDeltaValueCountForLOD(std::uint16_t /*unused*/) const override;
    void calculate(ControlsInputInstance* /*unused*/, JointsOutputInstance* /*unused*/, std::uint16_t /*unused*/) const override;
    void calculate(ControlsInputInstance* /*unused*/,
                   JointsOutputInstance* /*unused*/,
                   std::uint16_t /*unused*/,
                   std::uint16_t /*unused*/) const override;
    void load(terse::BinaryInputArchive<BoundedIOStream>& /*unused*/) override;
    void save(terse::BinaryOutputArchive<BoundedIOStream>& /*unused*/) override;
};

}  // namespace rl4
