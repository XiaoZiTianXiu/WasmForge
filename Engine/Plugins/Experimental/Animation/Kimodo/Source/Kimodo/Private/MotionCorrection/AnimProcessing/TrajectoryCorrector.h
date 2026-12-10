// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*
 * SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 *
 * Original code modified by Epic Games, Inc. to apply and validate velocity weights, handle empty input,
 * and remove unused RHS outputs to prevent invalid Eigen operations and MSVC C4723.
 */

// Epic modifications to the vendored NVIDIA motion correction port:
// - Added FDiffMatrixCache so the velocity and acceleration normal matrices are built once per clip length
//   instead of once per joint correction mask.
// - UpdateX now takes a right hand side that Interpolate computes once, plus reusable scratch buffers, so the
//   loop invariant dense copy and sparse matvec no longer run on every ADMM iteration.
// - The sparse LU factorization result is now checked and reported instead of silently solving with garbage.
// - Documented the off by one velocity weight indexing convention on ComputeDiffMats.

#pragma once

#include "CoreMinimal.h"

#include <Eigen/Sparse>

namespace UE::Kimodo
{
	// Velocity and acceleration normal matrices shared by every corrector built for the same clip length and
	// velocity weights. Only the margins differ between the per joint correctors, so these are loop invariant.
	struct FDiffMatrixCache
	{
		void Initialize(uint32 InNumFrames, const Eigen::VectorXd& VelocityWeights = Eigen::VectorXd());

		uint32 NumFrames = 0;
		Eigen::SparseMatrix<double> VelocityNormal;
		Eigen::SparseMatrix<double> AccelerationNormal;
	};

	class FTrajectoryCorrector
	{
	public:
		// Buffers reused across ADMM iterations so a solve does not allocate per iteration.
		struct FSolveScratch
		{
			Eigen::MatrixXd Rhs;
			Eigen::MatrixXd RhsReduced;
			Eigen::MatrixXd ReducedSolution;
		};

		// Row FrameIndex of OutVelocity is the difference between frames FrameIndex and FrameIndex + 1, but it is
		// weighted with VelocityWeights[FrameIndex], the weight of the preceding segment. Callers rely on that phase.
		static void ComputeDiffMats(Eigen::SparseMatrix<double>& OutVelocity,
		                            Eigen::SparseMatrix<double>& OutAcceleration,
		                            uint32 NumFrames,
		                            const Eigen::VectorXd& VelocityWeights = Eigen::VectorXd());

		FTrajectoryCorrector(const Eigen::VectorXd& Margins,
		                     float PosWeight,
		                     float VelWeight,
		                     float AccWeight,
		                     const Eigen::VectorXd& VelocityWeights = Eigen::VectorXd(),
		                     uint32 AdmmIters = 100);

		// Reuses already built normal matrices. SharedDiffMatrices must cover the same frame count as Margins.
		FTrajectoryCorrector(const Eigen::VectorXd& Margins,
		                     float PosWeight,
		                     float VelWeight,
		                     float AccWeight,
		                     const FDiffMatrixCache& SharedDiffMatrices,
		                     uint32 AdmmIters = 100);

		void Interpolate(Eigen::MatrixXd& OutTrajectory,
		                 const Eigen::MatrixXd& Observations,
		                 const Eigen::MatrixXd& RefPositions) const;

		// The part of the right hand side that does not change across ADMM iterations.
		void ComputeBaseRhs(Eigen::MatrixXd& OutBaseRhs,
		                    const Eigen::MatrixXd& RefPositions,
		                    const Eigen::MatrixXd& Observations) const;

		void UpdateX(Eigen::MatrixXd& Trajectory,
		             const Eigen::MatrixXd& MarginSplit,
		             const Eigen::MatrixXd& MarginDual,
		             const Eigen::MatrixXd& BaseRhs,
		             const Eigen::MatrixXd& Observations,
		             FSolveScratch& Scratch) const;

		void UpdateZ(Eigen::MatrixXd& MarginSplit,
		             const Eigen::MatrixXd& Trajectory,
		             const Eigen::MatrixXd& MarginTargets,
		             const Eigen::MatrixXd& MarginDual) const;

		void UpdateU(Eigen::MatrixXd& MarginDual,
		             const Eigen::MatrixXd& Trajectory,
		             const Eigen::MatrixXd& MarginSplit) const;

	private:
		void Build(const Eigen::VectorXd& Margins,
		           float PosWeight,
		           float VelWeight,
		           float AccWeight,
		           const Eigen::SparseMatrix<double>& VelocityNormal,
		           const Eigen::SparseMatrix<double>& AccelerationNormal);

		Eigen::SparseMatrix<double> SystemMatrix;
		Eigen::SparseLU<Eigen::SparseMatrix<double>> SystemLu;

		TArray<uint32> MarginLocs;
		TArray<double> MarginVals;

		TArray<uint32> UnconstrainedLocs;
		TArray<uint32> ConstrainedLocs;

		uint32 AdmmIters = 100;
		float AdmmStepsize = 1.0f;
		bool bIsFactorized = false;
	};
} // namespace UE::Kimodo
