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
// - Interpolate computes the loop invariant right hand side once and reuses scratch buffers, so the dense copy
//   and the sparse matvec no longer run on every ADMM iteration.
// - The sparse LU factorization result is now checked, and Interpolate returns the reference motion if it failed.
// - Documented the off by one velocity weight indexing convention on ComputeDiffMats.
// - Renamed single letter locals and corrected the literal types fed to Eigen and to FMath.

#include "TrajectoryCorrector.h"

namespace UE::Kimodo
{
	void FDiffMatrixCache::Initialize(uint32 InNumFrames, const Eigen::VectorXd& VelocityWeights)
	{
		NumFrames = InNumFrames;

		Eigen::SparseMatrix<double> Velocity;
		Eigen::SparseMatrix<double> Acceleration;
		FTrajectoryCorrector::ComputeDiffMats(Velocity, Acceleration, InNumFrames, VelocityWeights);

		VelocityNormal = Velocity.transpose() * Velocity;
		AccelerationNormal = Acceleration.transpose() * Acceleration;
	}

	void FTrajectoryCorrector::ComputeDiffMats(
		Eigen::SparseMatrix<double>& OutVelocity,
		Eigen::SparseMatrix<double>& OutAcceleration,
		uint32 NumFrames,
		const Eigen::VectorXd& VelocityWeights)
	{
		const uint32 NumVelocityRows = NumFrames > 0 ? NumFrames - 1 : 0;
		const uint32 NumAccelerationRows = NumFrames > 1 ? NumFrames - 2 : 0;
		OutVelocity.resize(NumVelocityRows, NumFrames);
		OutAcceleration.resize(NumAccelerationRows, NumFrames);
		if (NumVelocityRows == 0)
		{
			return;
		}

		TArray<Eigen::Triplet<double>> Triplets;
		Triplets.Reserve(FMath::Max(2 * NumVelocityRows, 3 * NumAccelerationRows));
		const bool bUseVelocityWeights = VelocityWeights.size() >= NumVelocityRows;
		for (uint32 FrameIndex = 0; FrameIndex < NumVelocityRows; ++FrameIndex)
		{
			// Row FrameIndex spans frames FrameIndex and FrameIndex + 1 but is weighted with the preceding
			// segment's weight. The caller duplicates weight 0 from weight 1 to match, so never reindex this.
			const double Weight = bUseVelocityWeights ? VelocityWeights[FrameIndex] : 1.0;
			Triplets.Emplace(FrameIndex, FrameIndex, -Weight);
			Triplets.Emplace(FrameIndex, FrameIndex + 1, Weight);
		}
		OutVelocity.setFromTriplets(Triplets.GetData(), Triplets.GetData() + Triplets.Num());

		Triplets.Reset();
		for (uint32 FrameIndex = 0; FrameIndex < NumAccelerationRows; ++FrameIndex)
		{
			Triplets.Emplace(FrameIndex, FrameIndex, -1.0);
			Triplets.Emplace(FrameIndex, FrameIndex + 1, 2.0);
			Triplets.Emplace(FrameIndex, FrameIndex + 2, -1.0);
		}
		OutAcceleration.setFromTriplets(Triplets.GetData(), Triplets.GetData() + Triplets.Num());
	}

	FTrajectoryCorrector::FTrajectoryCorrector(
		const Eigen::VectorXd& Margins, float PosWeight, float VelWeight, float AccWeight, const Eigen::VectorXd& VelocityWeights, uint32 AdmmIters
	)
		: AdmmIters(AdmmIters)
	{
		FDiffMatrixCache DiffMatrices;
		DiffMatrices.Initialize(uint32(Margins.rows()), VelocityWeights);
		Build(Margins, PosWeight, VelWeight, AccWeight, DiffMatrices.VelocityNormal, DiffMatrices.AccelerationNormal);
	}

	FTrajectoryCorrector::FTrajectoryCorrector(
		const Eigen::VectorXd& Margins, float PosWeight, float VelWeight, float AccWeight, const FDiffMatrixCache& SharedDiffMatrices,
		uint32 AdmmIters
	)
		: AdmmIters(AdmmIters)
	{
		const uint32 NumFrames = uint32(Margins.rows());
		if (SharedDiffMatrices.NumFrames == NumFrames)
		{
			Build(Margins, PosWeight, VelWeight, AccWeight, SharedDiffMatrices.VelocityNormal, SharedDiffMatrices.AccelerationNormal);
			return;
		}

		ensureMsgf(false, TEXT("Shared difference matrices cover %u frames but the margins cover %u."), SharedDiffMatrices.NumFrames, NumFrames);

		FDiffMatrixCache DiffMatrices;
		DiffMatrices.Initialize(NumFrames);
		Build(Margins, PosWeight, VelWeight, AccWeight, DiffMatrices.VelocityNormal, DiffMatrices.AccelerationNormal);
	}

	void FTrajectoryCorrector::Build(
		const Eigen::VectorXd& Margins,
		float PosWeight,
		float VelWeight,
		float AccWeight,
		const Eigen::SparseMatrix<double>& VelocityNormal,
		const Eigen::SparseMatrix<double>& AccelerationNormal)
	{
		// Minimize weighted position, velocity, and acceleration changes while satisfying frame constraints.
		// Negative margins are unconstrained, zero margins pin, and positive margins bound target distance.
		// ADMM updates follow equations 8 through 10: https://mattoverby.net/files/admm-pd-overby17.pdf

		const uint32 NumFrames = uint32(Margins.rows());
		UnconstrainedLocs.Reserve(NumFrames);
		ConstrainedLocs.Reserve(NumFrames);
		MarginLocs.Reserve(NumFrames);
		MarginVals.Reserve(NumFrames);
		for (uint32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			if (Margins[FrameIndex] > 0.0)
			{
				MarginLocs.Add(FrameIndex);
				MarginVals.Add(Margins[FrameIndex]);
			}

			if (Margins[FrameIndex] == 0.0)
			{
				ConstrainedLocs.Add(FrameIndex);
			}
			else
			{
				UnconstrainedLocs.Add(FrameIndex);
			}
		}

		Eigen::SparseMatrix<double> Identity(NumFrames, NumFrames);
		Identity.setIdentity();

		SystemMatrix = PosWeight * Identity + VelWeight * VelocityNormal + AccWeight * AccelerationNormal;

		double DiagMax = 0.0;
		for (uint32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			DiagMax = FMath::Max(SystemMatrix.coeff(FrameIndex, FrameIndex), DiagMax);
		}
		AdmmStepsize = 0.5f * FMath::Sqrt(float(DiagMax));

		TArray<Eigen::Triplet<double>> TripletList;
		TripletList.Reserve(FMath::Max(MarginLocs.Num(), UnconstrainedLocs.Num()));

		Eigen::SparseMatrix<double> MarginSystem(NumFrames, NumFrames);
		for (uint32 MarginLoc : MarginLocs)
		{
			TripletList.Emplace(MarginLoc, MarginLoc, double(AdmmStepsize));
		}
		MarginSystem.setFromTriplets(TripletList.GetData(), TripletList.GetData() + TripletList.Num());
		MarginSystem += SystemMatrix;

		TripletList.Reset();
		Eigen::SparseMatrix<double> Selector(UnconstrainedLocs.Num(), NumFrames);
		for (int32 RowIndex = 0; RowIndex < UnconstrainedLocs.Num(); ++RowIndex)
		{
			TripletList.Emplace(RowIndex, UnconstrainedLocs[RowIndex], 1.0);
		}
		Selector.setFromTriplets(TripletList.GetData(), TripletList.GetData() + TripletList.Num());
		MarginSystem = Selector * MarginSystem * Selector.transpose();

		if (!UnconstrainedLocs.IsEmpty())
		{
			SystemLu.compute(MarginSystem);
			bIsFactorized = SystemLu.info() == Eigen::Success;
			ensureMsgf(bIsFactorized, TEXT("Trajectory corrector failed to factorize its %u frame system."), NumFrames);
		}
	}

	void FTrajectoryCorrector::Interpolate(Eigen::MatrixXd& OutTrajectory, const Eigen::MatrixXd& Observations,
	                                       const Eigen::MatrixXd& RefPositions) const
	{
		if (ConstrainedLocs.IsEmpty() && MarginLocs.IsEmpty())
		{
			OutTrajectory = RefPositions;
			return;
		}

		// Solving against a failed factorization would produce garbage, so keep the reference motion instead.
		if (!UnconstrainedLocs.IsEmpty() && !bIsFactorized)
		{
			OutTrajectory = RefPositions;
			return;
		}

		const uint32 NumCols = uint32(OutTrajectory.cols());

		// The base right-hand side only depends on the reference positions and the observations, so the dense
		// copy and the sparse product it needs are hoisted out of the ADMM loop below.
		Eigen::MatrixXd BaseRhs;
		ComputeBaseRhs(BaseRhs, RefPositions, Observations);

		FSolveScratch Scratch;
		if (MarginLocs.IsEmpty())
		{
			UpdateX(OutTrajectory, Eigen::MatrixXd(0, NumCols), Eigen::MatrixXd(0, NumCols), BaseRhs, Observations, Scratch);
			return;
		}

		OutTrajectory = RefPositions;
		Eigen::MatrixXd MarginSplit(MarginLocs.Num(), NumCols);
		Eigen::MatrixXd MarginTargets(MarginLocs.Num(), NumCols);
		Eigen::MatrixXd MarginDual(MarginLocs.Num(), NumCols);
		for (int32 MarginIndex = 0; MarginIndex < MarginLocs.Num(); ++MarginIndex)
		{
			for (uint32 ColumnIndex = 0; ColumnIndex < NumCols; ++ColumnIndex)
			{
				MarginTargets(MarginIndex, ColumnIndex) = Observations(MarginLocs[MarginIndex], ColumnIndex);
				MarginSplit(MarginIndex, ColumnIndex) = RefPositions(MarginLocs[MarginIndex], ColumnIndex);
				MarginDual(MarginIndex, ColumnIndex) = 0.0;
			}
		}

		for (uint32 Iteration = 0; Iteration < AdmmIters; ++Iteration)
		{
			UpdateX(OutTrajectory, MarginSplit, MarginDual, BaseRhs, Observations, Scratch);
			UpdateZ(MarginSplit, OutTrajectory, MarginTargets, MarginDual);
			UpdateU(MarginDual, OutTrajectory, MarginSplit);
		}
	}

	void FTrajectoryCorrector::ComputeBaseRhs(
		Eigen::MatrixXd& OutBaseRhs,
		const Eigen::MatrixXd& RefPositions, // reference positions - defines the original shape of the curve that we want to preserve
		const Eigen::MatrixXd& Observations // target positions for constraints
	) const
	{
		const uint32 NumCols = uint32(RefPositions.cols());

		Eigen::MatrixXd RefMinusObservations(RefPositions);
		for (uint32 ConstrainedLoc : ConstrainedLocs)
		{
			for (uint32 ColumnIndex = 0; ColumnIndex < NumCols; ++ColumnIndex)
			{
				RefMinusObservations(ConstrainedLoc, ColumnIndex) -= Observations(ConstrainedLoc, ColumnIndex);
			}
		}

		OutBaseRhs = SystemMatrix * RefMinusObservations;
	}

	void FTrajectoryCorrector::UpdateX(
		Eigen::MatrixXd& Trajectory,
		const Eigen::MatrixXd& MarginSplit,
		const Eigen::MatrixXd& MarginDual,
		const Eigen::MatrixXd& BaseRhs,
		const Eigen::MatrixXd& Observations, // target positions for constraints
		FSolveScratch& Scratch
	) const
	{
		const uint32 NumCols = uint32(Trajectory.cols());

		// Solve the weighted trajectory system on unpinned frames, using ADMM for positive margins.
		// The right-hand side combines the precomputed base with the current margin split and dual.
		Scratch.Rhs = BaseRhs;
		for (int32 MarginIndex = 0; MarginIndex < MarginLocs.Num(); ++MarginIndex)
		{
			const uint32 FullIndex = MarginLocs[MarginIndex];
			for (uint32 ColumnIndex = 0; ColumnIndex < NumCols; ++ColumnIndex)
			{
				Scratch.Rhs(FullIndex, ColumnIndex) += AdmmStepsize * (MarginSplit(MarginIndex, ColumnIndex) - MarginDual(MarginIndex, ColumnIndex));
			}
		}

		// Eliminate pinned variables before solving, then restore their exact target values.
		const int32 NumRowsReduced = UnconstrainedLocs.Num();
		Scratch.RhsReduced.resize(NumRowsReduced, NumCols);
		for (int32 RowIndex = 0; RowIndex < NumRowsReduced; ++RowIndex)
		{
			const uint32 FullIndex = UnconstrainedLocs[RowIndex];
			for (uint32 ColumnIndex = 0; ColumnIndex < NumCols; ++ColumnIndex)
			{
				Scratch.RhsReduced(RowIndex, ColumnIndex) = Scratch.Rhs(FullIndex, ColumnIndex);
			}
		}

		if (NumRowsReduced > 0)
		{
			Scratch.ReducedSolution = SystemLu.solve(Scratch.RhsReduced);
		}

		for (int32 RowIndex = 0; RowIndex < NumRowsReduced; ++RowIndex)
		{
			const uint32 FullIndex = UnconstrainedLocs[RowIndex];
			for (uint32 ColumnIndex = 0; ColumnIndex < NumCols; ++ColumnIndex)
			{
				Trajectory(FullIndex, ColumnIndex) = Scratch.ReducedSolution(RowIndex, ColumnIndex);
			}
		}
		for (uint32 ConstrainedLoc : ConstrainedLocs)
		{
			for (uint32 ColumnIndex = 0; ColumnIndex < NumCols; ++ColumnIndex)
			{
				Trajectory(ConstrainedLoc, ColumnIndex) = Observations(ConstrainedLoc, ColumnIndex);
			}
		}
	}

	void FTrajectoryCorrector::UpdateZ(
		Eigen::MatrixXd& MarginSplit, const Eigen::MatrixXd& Trajectory, const Eigen::MatrixXd& MarginTargets, const Eigen::MatrixXd& MarginDual
	) const
	{
		const uint32 NumCols = uint32(MarginSplit.cols());

		for (int32 MarginIndex = 0; MarginIndex < MarginLocs.Num(); ++MarginIndex)
		{
			// z_diffs = S x + u - z_t
			const uint32 FullIndex = MarginLocs[MarginIndex];
			for (uint32 ColumnIndex = 0; ColumnIndex < NumCols; ++ColumnIndex)
			{
				MarginSplit(MarginIndex, ColumnIndex) =
					Trajectory(FullIndex, ColumnIndex) + MarginDual(MarginIndex, ColumnIndex) - MarginTargets(MarginIndex, ColumnIndex);
			}

			// find the norm of the current z diff vector:
			double SplitDiffNorm = 0.0;
			for (uint32 ColumnIndex = 0; ColumnIndex < NumCols; ++ColumnIndex)
			{
				const double SplitDiff = MarginSplit(MarginIndex, ColumnIndex);
				SplitDiffNorm += SplitDiff * SplitDiff;
			}
			SplitDiffNorm = FMath::Sqrt(SplitDiffNorm);

			// if the norm is greater than the margin size, we need to rescale
			// the diff:
			if (SplitDiffNorm > MarginVals[MarginIndex])
			{
				for (uint32 ColumnIndex = 0; ColumnIndex < NumCols; ++ColumnIndex)
				{
					MarginSplit(MarginIndex, ColumnIndex) = MarginSplit(MarginIndex, ColumnIndex) * MarginVals[MarginIndex] / SplitDiffNorm;
				}
			}

			// add the diff back on to the target:
			for (uint32 ColumnIndex = 0; ColumnIndex < NumCols; ++ColumnIndex)
			{
				MarginSplit(MarginIndex, ColumnIndex) = MarginTargets(MarginIndex, ColumnIndex) + MarginSplit(MarginIndex, ColumnIndex);
			}
		}
	}

	void FTrajectoryCorrector::UpdateU(Eigen::MatrixXd& MarginDual, const Eigen::MatrixXd& Trajectory, const Eigen::MatrixXd& MarginSplit) const
	{
		const uint32 NumCols = uint32(MarginSplit.cols());

		// u += S x - z
		for (int32 MarginIndex = 0; MarginIndex < MarginLocs.Num(); ++MarginIndex)
		{
			const uint32 FullIndex = MarginLocs[MarginIndex];
			for (uint32 ColumnIndex = 0; ColumnIndex < NumCols; ++ColumnIndex)
			{
				MarginDual(MarginIndex, ColumnIndex) += Trajectory(FullIndex, ColumnIndex) - MarginSplit(MarginIndex, ColumnIndex);
			}
		}
	}
} // namespace UE::Kimodo
