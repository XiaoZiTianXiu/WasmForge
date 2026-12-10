// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "riglogic/rbf/cpu/AdditiveRBFSolver.h"

namespace rl4 {

AdditiveRBFSolver::AdditiveRBFSolver(MemoryResource* memRes) :
    RBFSolver(memRes) {
}

AdditiveRBFSolver::AdditiveRBFSolver(const RBFSolverRecipe& recipe, MemoryResource* memRes) :
    RBFSolver(recipe, memRes) {
}

RBFSolverType AdditiveRBFSolver::getSolverType() const {
    return RBFSolverType::Additive;
}

void AdditiveRBFSolver::solve(ArrayView<float> input, ArrayView<float> /*unused*/, ArrayView<float> outputWeights) const {
    convertInput(input);
    getDistanceWeight(targets, input, outputWeights, radius);

    normalizeAndCutOff(outputWeights);
}

}  // namespace rl4
