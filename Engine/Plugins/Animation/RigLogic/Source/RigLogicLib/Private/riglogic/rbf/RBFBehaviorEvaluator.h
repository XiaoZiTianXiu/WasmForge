// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "riglogic/TypeDefs.h"
#include "riglogic/rbf/RBFBehaviorOutputInstance.h"

namespace rl4 {

class ControlsInputInstance;

class RBFBehaviorEvaluator {
public:
    using Pointer = UniqueInstance<RBFBehaviorEvaluator>::PointerType;

protected:
    virtual ~RBFBehaviorEvaluator();

public:
    virtual RBFBehaviorOutputInstance::Pointer createInstance(MemoryResource* instanceMemRes) const = 0;
    virtual ConstArrayView<std::uint16_t> getSolverIndicesForLOD(std::uint16_t lod) const = 0;
    virtual void calculate(ControlsInputInstance* inputs,
                           RBFBehaviorOutputInstance* intermediateOutputs,
                           std::uint16_t lod) const = 0;
    virtual void calculate(ControlsInputInstance* inputs,
                           RBFBehaviorOutputInstance* intermediateOutputs,
                           std::uint16_t lod,
                           std::uint16_t solverIndex) const = 0;
    virtual void load(terse::BinaryInputArchive<BoundedIOStream>& archive) = 0;
    virtual void save(terse::BinaryOutputArchive<BoundedIOStream>& archive) = 0;
};

}  // namespace rl4
