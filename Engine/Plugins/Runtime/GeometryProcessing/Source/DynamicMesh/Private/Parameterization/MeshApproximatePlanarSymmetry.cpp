// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Parameterization/MeshApproximatePlanarSymmetry.h"

#include "Algo/Sort.h"
#include "Async/ParallelFor.h"
#include "DynamicMesh/MeshNormals.h"
#include "Math/RandomStream.h"
#include "MeshCurvature.h"
#include "MeshQueries.h"
#include "MatrixTypes.h"
#include "Spatial/PointHashGrid3.h"
#include "Spatial/PriorityOrderPoints.h"
#include "VectorTypes.h"
#include "VectorUtil.h"

namespace UE::Geometry::MeshApproximatePlanarSymmetryLocals
{
	// Hard cap on NumSignificantPoints; Find()'s O(NumSig^2) candidate enumeration becomes impractical beyond this.
	constexpr int32 MaxNumSignificantPoints = 5000;

	// Reservoir cap on filter-passing pairs in Find(). Uniform-curvature meshes (sphere etc.) let nearly every
	// pair through, exploding O(NumSig^3) ScorePlane work; reservoir-sampling keeps the subset representative.
	constexpr int32 CandidateReservoirSize = 10000;

	// Fixed seed for the reservoir sampler; identical inputs produce identical Find() output.
	constexpr int32 CandidateReservoirSeed = 0x5A11E7;

	struct FSignificantPoint
	{
		FVector3d Pos;
		FVector3d Normal;
		double Kappa = 0.0;       // signed scaled Gaussian curvature (see ScaledGaussianCurvature in PopulateContext)
	};

	// A candidate mirror plane generated from a pair of significant points: the perpendicular bisector.
	struct FCandidatePlane
	{
		FVector3d Origin;   // midpoint of the source pair
		FVector3d Normal;   // normalized connecting direction (xi - xj)
	};

	// Shared inputs for Find/FindConstrained/RefinePlane.
	struct FSearchContext
	{
		const FDynamicMesh3& Mesh;
		FAxisAlignedBox3d Bounds;
		double BboxDiag;
		double CosNormalThreshold;
		double MirrorTolerance;
		FMeshNormals MeshNormals;
		TArray<FSignificantPoint> Sig;
		TPointHashGrid3<int32, double> VertGrid;

		FSearchContext(const FDynamicMesh3& InMesh, const FAxisAlignedBox3d& InBounds,
			double InCosNormalThreshold, double InMirrorTolerance)
			: Mesh(InMesh)
			, Bounds(InBounds)
			, BboxDiag(InBounds.DiagonalLength())
			, CosNormalThreshold(InCosNormalThreshold)
			, MirrorTolerance(InMirrorTolerance)
			, MeshNormals(&InMesh)
			, VertGrid(InMirrorTolerance, -1)
		{}
	};

	// @return true only if both curvatures are non-trivial, have the same sign, and their magnitude ratio is >= S
	static bool CurvatureRatioPasses(double Ki, double Kj, double S)
	{
		if (Ki * Kj <= UE_DOUBLE_KINDA_SMALL_NUMBER * UE_DOUBLE_KINDA_SMALL_NUMBER)
		{
			return false;
		}
		const double AbsKi = FMath::Abs(Ki);
		const double AbsKj = FMath::Abs(Kj);
		const double Ratio = (AbsKi < AbsKj) ? (AbsKi / AbsKj) : (AbsKj / AbsKi);
		return Ratio >= S;
	}

	// Convert the public angle tolerance (degrees) to the cosine threshold the dot-product alignment tests use.
	static double ComputeCosNormalThreshold(double NormalAlignmentToleranceDeg)
	{
		return FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(NormalAlignmentToleranceDeg, 0.0, 90.0)));
	}

	// Mirror-match tolerance: user value if positive, else max(mean edge length, 1.5% of bbox diagonal).
	// (the default tolerance was chosen heuristically from a small test-set of symmetric and near-symmetric meshes)
	constexpr double MirrorToleranceMinFraction = 0.015;
	static double ComputeMirrorTolerance(const FDynamicMesh3& Mesh, double BboxDiag, double MirrorMatchDistanceRel)
	{
		if (MirrorMatchDistanceRel > 0.0)
		{
			return MirrorMatchDistanceRel * BboxDiag;
		}
		double SumEdgeLength = 0.0;
		int32 NumEdgesCounted = 0;
		for (int32 EID : Mesh.EdgeIndicesItr())
		{
			FVector3d EA, EB;
			if (Mesh.GetEdgeV(EID, EA, EB))
			{
				SumEdgeLength += FVector3d::Distance(EA, EB);
				++NumEdgesCounted;
			}
		}
		const double AvgEdgeLength = (NumEdgesCounted > 0) ? (SumEdgeLength / static_cast<double>(NumEdgesCounted)) : (BboxDiag * MirrorToleranceMinFraction);
		return FMath::Max(AvgEdgeLength, BboxDiag * MirrorToleranceMinFraction);
	}

	// Project the bounds center onto the (Normal, AnyPointOnPlane) plane. Used so returned FFrame3d
	// origins consistently sit at the bounds center, independent of the algorithm's working anchor.
	static FVector3d CenteredPlaneOrigin(const FAxisAlignedBox3d& Bounds, const FVector3d& Normal, const FVector3d& AnyPointOnPlane)
	{
		const FVector3d Center = Bounds.Center();
		return Center - (Center - AnyPointOnPlane).Dot(Normal) * Normal;
	}

	// Populate context's MeshNormals, Sig, and VertGrid. Returns true if there are at least 2 significant points.
	static bool PopulateContext(FSearchContext& Ctx, int32 NumSignificantPoints)
	{
		Ctx.MeshNormals.ComputeVertexNormals(false, true);

		const int32 MaxVID = Ctx.Mesh.MaxVertexID();
		// ScaledGaussianCurvature = raw Gaussian curvature * BboxDiag^2 -- dimensionless, so comparisons
		// and thresholds (CurvatureRatioPasses, etc.) are invariant under uniform mesh scaling.
		// Note this computes 'curvature' of boundary vertices as well; the formula used there turns
		// into an angle defect, which is also reflection-invariant, so still works for matching.
		TArray<double> ScaledGaussianCurvature;
		ScaledGaussianCurvature.Init(0.0, MaxVID);
		const FDynamicMesh3& Mesh = Ctx.Mesh;
		const double KappaScale = Ctx.BboxDiag * Ctx.BboxDiag;
		ParallelFor(MaxVID, [&Mesh, &ScaledGaussianCurvature, KappaScale](int32 VID)
		{
			if (Mesh.IsVertex(VID))
			{
				ScaledGaussianCurvature[VID] = UE::MeshCurvature::GaussianCurvature(Mesh, VID) * KappaScale;
			}
		});

		TArray<int32> CandidateVIDs;
		TArray<FVector3d> CandidatePositions;
		TArray<float> CandidateWeights;
		CandidateVIDs.Reserve(MaxVID);
		CandidatePositions.Reserve(MaxVID);
		CandidateWeights.Reserve(MaxVID);
		for (int32 VID = 0; VID < MaxVID; ++VID)
		{
			if (Mesh.IsVertex(VID))
			{
				CandidateVIDs.Add(VID);
				CandidatePositions.Add(Mesh.GetVertex(VID));
				CandidateWeights.Add(static_cast<float>(FMath::Abs(ScaledGaussianCurvature[VID])));
			}
		}

		if (CandidatePositions.Num() < 2)
		{
			return false;
		}

		// Curvature-weighted but spatially-spread: prevents clumping on a single feature.
		const int32 RequestedCount = FMath::Clamp(NumSignificantPoints, 2, MaxNumSignificantPoints);
		FPriorityOrderPoints Priority;
		Priority.ComputeUniformSpaced(
			TArrayView<const FVector3d>(CandidatePositions),
			TArrayView<const float>(CandidateWeights),
			RequestedCount);

		const int32 NumSig = FMath::Min(RequestedCount, CandidatePositions.Num());
		Ctx.Sig.Reserve(NumSig);
		for (int32 k = 0; k < NumSig; ++k)
		{
			const int32 CandIdx = Priority.Order[k];
			const int32 VID = CandidateVIDs[CandIdx];
			Ctx.Sig.Add(FSignificantPoint{ Mesh.GetVertex(VID), Ctx.MeshNormals[VID], ScaledGaussianCurvature[VID] });
		}

		Ctx.VertGrid.Reserve(MaxVID);
		for (int32 VID = 0; VID < MaxVID; ++VID)
		{
			if (Mesh.IsVertex(VID))
			{
				Ctx.VertGrid.InsertPointUnsafe(VID, Mesh.GetVertex(VID));
			}
		}

		return Ctx.Sig.Num() >= 2;
	}

	// Count significant points whose mirror lands on a mesh vertex whose own normal matches the mirrored source normal.
	static int32 ScorePlane(const FSearchContext& Ctx, const FVector3d& N, const FVector3d& O)
	{
		int32 NumMatches = 0;
		for (int32 i = 0; i < Ctx.Sig.Num(); ++i)
		{
			const FVector3d Mirrored = Ctx.Sig[i].Pos - 2.0 * ((Ctx.Sig[i].Pos - O).Dot(N)) * N;
			const FVector3d MirroredNormal = Ctx.Sig[i].Normal - 2.0 * Ctx.Sig[i].Normal.Dot(N) * N;
			const TPair<int32, double> Hit = Ctx.VertGrid.FindNearestInRadius(
				Mirrored, Ctx.MirrorTolerance,
				[&Ctx, &Mirrored](int32 VID) { return FVector3d::DistSquared(Ctx.Mesh.GetVertex(VID), Mirrored); },
				[&Ctx, &MirroredNormal](int32 VID) { return Ctx.MeshNormals[VID].Dot(MirroredNormal) < Ctx.CosNormalThreshold; });
			if (Hit.Key != -1)
			{
				++NumMatches;
			}
		}
		return NumMatches;
	}

	// Sum of |R| symmetric-objective residuals (the cost ICP minimizes), via closest-point-on-surface.
	// RefinePlane uses this for its accept/revert safeguard. Unmatched points are charged 2*MirrorTolerance,
	// which is the upper bound on |R| for a matched point (|Xim-Qi| <= MirrorTolerance and |V| <= 2),
	// ensuring losing a match always increases the sum so the safeguard never prefers no-matches.
	static double SumResidualAtPlane(const FSearchContext& Ctx, const FDynamicMeshAABBTree3& Tree,
		const FVector3d& N, double d)
	{
		const FDynamicMesh3& Mesh = *Tree.GetMesh();
		IMeshSpatial::FQueryOptions QOpts;
		QOpts.MaxDistance = Ctx.MirrorTolerance;
		const double UnmatchedPenalty = 2.0 * Ctx.MirrorTolerance;

		double Sum = 0.0;
		for (int32 i = 0; i < Ctx.Sig.Num(); ++i)
		{
			const FVector3d& Xi = Ctx.Sig[i].Pos;
			const FVector3d& Ni = Ctx.Sig[i].Normal;
			const double Si = Xi.Dot(N) - d;
			const FVector3d Xim = Xi - 2.0 * Si * N;
			const FVector3d Nim = Ni - 2.0 * Ni.Dot(N) * N;

			double NearestDistSqr = 0.0;
			const int32 TriID = Tree.FindNearestTriangle(Xim, NearestDistSqr, QOpts);
			if (TriID == IndexConstants::InvalidID)
			{
				Sum += UnmatchedPenalty;
				continue;
			}

			const FDistPoint3Triangle3d TriDist = TMeshQueries<FDynamicMesh3>::TriangleDistance(Mesh, TriID, Xim);
			const FVector3d Qi = TriDist.ClosestTrianglePoint;
			const FIndex3i Tri = Mesh.GetTriangle(TriID);
			FVector3d Nq = TriDist.TriangleBaryCoords.X * Ctx.MeshNormals[Tri.A]
			             + TriDist.TriangleBaryCoords.Y * Ctx.MeshNormals[Tri.B]
			             + TriDist.TriangleBaryCoords.Z * Ctx.MeshNormals[Tri.C];
			if (!Nq.Normalize())
			{
				Sum += UnmatchedPenalty;
				continue;
			}
			const FVector3d V = Nim + Nq;
			Sum += FMath::Abs((Xim - Qi).Dot(V));
		}
		return Sum;
	}


	// Search symmetric offsets around bounds center along Normal; return the best (origin, score).
	// Step is half the mirror tolerance, or 1% of the projected half-extent, capping per-side count at ~100.
	static void FindBestOffsetAlongNormal(const FSearchContext& Ctx, const FVector3d& Normal, FVector3d& OutOrigin, int32& OutScore)
	{
		const FVector3d Center = Ctx.Bounds.Center();
		const FVector3d Extent = Ctx.Bounds.Max - Ctx.Bounds.Min;
		const double FullExtent = FMath::Abs(Normal.X) * Extent.X + FMath::Abs(Normal.Y) * Extent.Y + FMath::Abs(Normal.Z) * Extent.Z;
		const double HalfExtent = 0.5 * FullExtent;
		const double TargetStep = FMath::Max(Ctx.MirrorTolerance * 0.5, HalfExtent * 0.01);
		const int32 HalfCount = static_cast<int32>(FMath::FloorToDouble(HalfExtent / TargetStep));

		int32 BestScore = -1;
		FVector3d BestOrigin = Center;
		for (int32 s = -HalfCount; s <= HalfCount; ++s)
		{
			const FVector3d TrialOrigin = Center + static_cast<double>(s) * TargetStep * Normal;
			const int32 TrialScore = ScorePlane(Ctx, Normal, TrialOrigin);
			if (TrialScore > BestScore)
			{
				BestScore = TrialScore;
				BestOrigin = TrialOrigin;
			}
		}
		OutOrigin = BestOrigin;
		OutScore = BestScore;
	}
	
	// Iterative refinement core: runs ICP iterations on an already-populated context and returns the
	// updated plane in InOutPlane. Shared between the public RefinePlane (which builds its own context)
	// and the Find/FindConstrained refine path (which reuses the search context already populated for
	// scoring). See RefinePlane()'s docstring for behavior.
	static bool RefinePlaneImpl(
		const FMeshApproximatePlanarSymmetry& Settings,
		const FSearchContext& Ctx,
		const FDynamicMeshAABBTree3& Tree,
		FFrame3d& InOutPlane,
		bool bLockNormal)
	{
		if (!ensure(Tree.GetMesh() == &Ctx.Mesh))
		{
			return false;  // triangle IDs from Tree queries are only valid against Tree's own mesh and its normals
		}
		const FDynamicMesh3& Mesh = Ctx.Mesh;
		const FAxisAlignedBox3d& Bounds = Ctx.Bounds;
		const double BboxDiag = Ctx.BboxDiag;

		const FFrame3d InitialPlane = InOutPlane;
		FVector3d N = InOutPlane.Z();
		if (!N.Normalize())
		{
			return false;
		}
		double d = InOutPlane.Origin.Dot(N);   // plane equation: p . N = d

		const double OriginTolAbs = Settings.RefinementOriginTolerance * BboxDiag;
		const int32 MaxIters = FMath::Max(Settings.MaxRefinementIterations, 1);
		// Scaling factor to make the fit scale-independent
		const double InvDiag = 1.0 / BboxDiag;
		// Pivot tangent rotations around the bounds center via (Xi - Centroid) in the gradient: makes the
		// system translation-invariant. The offset update has a coupling term to match this parameterization.
		const FVector3d Centroid = Bounds.Center();

		bool bAnyIterationRan = false;
		for (int32 Iter = 0; Iter < MaxIters; ++Iter)
		{
			// 3-DOF mode solves J^T J x = -J^T r for x = (T1Offset, T2Offset, PlaneOffset/Diag) where T1/T2
			// are tangent rotations of N. 1-DOF (bLockNormal) skips the tangent rows and just solves for offset.

			FVector3d T1, T2;
			VectorUtil::MakePerpVectors<double>(N, T1, T2);

			double A00 = 0, A01 = 0, A02 = 0, A11 = 0, A12 = 0, A22 = 0;
			double B0 = 0, B1 = 0, B2 = 0;
			int32 NumCorr = 0;

			IMeshSpatial::FQueryOptions QOpts;
			QOpts.MaxDistance = Ctx.MirrorTolerance;

			for (int32 i = 0; i < Ctx.Sig.Num(); ++i)
			{
				const FVector3d& Xi = Ctx.Sig[i].Pos;
				const FVector3d& Ni = Ctx.Sig[i].Normal;
				const double Si = Xi.Dot(N) - d;        // signed distance from Xi to plane (N, d)
				const FVector3d Xim = Xi - 2.0 * Si * N;        // mirror of Xi
				const FVector3d Nim = Ni - 2.0 * Ni.Dot(N) * N; // mirror of Ni

				// Closest point on the mesh surface to the mirrored source, capped at MirrorTolerance to
				// exclude legitimately-unmatched features in partial-symmetry inputs.
				double NearestDistSqr = 0.0;
				const int32 TriID = Tree.FindNearestTriangle(Xim, NearestDistSqr, QOpts);
				if (TriID == IndexConstants::InvalidID)
				{
					continue;
				}

				FDistPoint3Triangle3d TriDist = TMeshQueries<FDynamicMesh3>::TriangleDistance(Mesh, TriID, Xim);
				const FVector3d Qi = TriDist.ClosestTrianglePoint;

				// Barycentric-interpolated per-vertex normal at the closest point: more stable than the
				// face normal on sculpted meshes with asymmetric triangulation.
				const FIndex3i Tri = Mesh.GetTriangle(TriID);
				FVector3d Nq = TriDist.TriangleBaryCoords.X * Ctx.MeshNormals[Tri.A]
				             + TriDist.TriangleBaryCoords.Y * Ctx.MeshNormals[Tri.B]
				             + TriDist.TriangleBaryCoords.Z * Ctx.MeshNormals[Tri.C];
				if (!Nq.Normalize())
				{
					continue;
				}

				const FVector3d V = Nim + Nq;        // symmetric-objective combined normal
				const double c = V.Dot(N);
				const double J2 = 2.0 * c;
				const double R  = (Xim - Qi).Dot(V) * InvDiag;

				if (bLockNormal)
				{
					A22 += J2 * J2;
					B2  += J2 * R;
				}
				else
				{
					// Position term uses (Xi - Centroid) so tangent rotation pivots around Centroid -- translation-invariant.
					const FVector3d G = -2.0 * c * (Xi - Centroid) - 2.0 * Si * V;
					const double J0 = G.Dot(T1) * InvDiag;
					const double J1 = G.Dot(T2) * InvDiag;

					A00 += J0 * J0;  A01 += J0 * J1;  A02 += J0 * J2;
					A11 += J1 * J1;  A12 += J1 * J2;
					A22 += J2 * J2;
					B0 += J0 * R;  B1 += J1 * R;  B2 += J2 * R;
				}
				++NumCorr;
			}

			if (NumCorr < Settings.MinRefinementCorrespondences)
			{
				break;
			}

			double PlaneOffset = 0.0;
			double T1Offset = 0.0, T2Offset = 0.0;
			if (bLockNormal)
			{
				// Note we skip regularization for the simple 1-D case
				if (FMath::Abs(A22) < UE_DOUBLE_KINDA_SMALL_NUMBER)
				{
					break;
				}
				PlaneOffset = (-B2 / A22) * BboxDiag;
				d += PlaneOffset;
				bAnyIterationRan = true;
			}
			else
			{
				// Tikhonov damps rank-deficient null directions toward the closest-to-current-plane solution
				// rather than letting the solve free-slide along a symmetry family. Fraction of Trace(A) so
				// relative damping is scale-invariant; the determinant check below catches true singularity.
				const double Lambda = Settings.RefinementDampingWeight * (A00 + A11 + A22);
				A00 += Lambda;  A11 += Lambda;  A22 += Lambda;

				const FMatrix3d A(A00, A01, A02,
				                  A01, A11, A12,
				                  A02, A12, A22);
				bool bInverted = false;
				const FMatrix3d AInv = A.Inverse(bInverted, UE_DOUBLE_KINDA_SMALL_NUMBER);
				if (!bInverted)
				{
					break;  // near-singular -- stop ICP
				}
				const FVector3d Delta = AInv * FVector3d(-B0, -B1, -B2);
				T1Offset    = Delta.X;
				T2Offset    = Delta.Y;
				PlaneOffset = Delta.Z * BboxDiag;

				FVector3d NewN = N + T1Offset * T1 + T2Offset * T2;
				if (!NewN.Normalize())
				{
					break;
				}
				// Coupling term keeps the centroid's signed distance to the plane fixed under the rotation
				// (PlaneOffset is the independent shift on top). Without it, rotation swings through the origin.
				d += PlaneOffset + Centroid.Dot(NewN - N);
				N = NewN;
				bAnyIterationRan = true;
			}

			const double AngleDelta = FMath::Sqrt(T1Offset * T1Offset + T2Offset * T2Offset);
			if (AngleDelta < Settings.RefinementAngleTolerance && FMath::Abs(PlaneOffset) < OriginTolAbs)
			{
				break;
			}
		}

		if (!bAnyIterationRan)
		{
			return false;
		}

		// d*N is any point on the (N, d) plane, suitable as the helper's "AnyPointOnPlane".
		const FVector3d RefinedO = CenteredPlaneOrigin(Bounds, N, d * N);

		// Revert if the refined residual is worse than the input's
		const FVector3d InitN = InitialPlane.Z();
		const double InitD = InitialPlane.Origin.Dot(InitN);
		const double InitialResid = SumResidualAtPlane(Ctx, Tree, InitN, InitD);
		const double RefinedResid = SumResidualAtPlane(Ctx, Tree, N, d);
		if (RefinedResid > InitialResid)
		{
			return false;
		}

		InOutPlane = FFrame3d(RefinedO, N);
		return true;
	}
}

namespace UE::Geometry
{

bool FMeshApproximatePlanarSymmetry::Find(
	const FDynamicMesh3& Mesh,
	FResult& ResultOut,
	const FDynamicMeshAABBTree3* RefineTree) const
{
	using namespace MeshApproximatePlanarSymmetryLocals;

	ResultOut = FResult();

	if (Mesh.VertexCount() == 0)
	{
		return false;
	}

	const FAxisAlignedBox3d Bounds = Mesh.GetBounds(true);
	if (Bounds.MaxDim() <= 0.0)
	{
		return false;
	}

	const double BboxDiag = Bounds.DiagonalLength();
	const double MirrorTolerance = ComputeMirrorTolerance(Mesh, BboxDiag, MirrorMatchDistanceRel);
	FSearchContext Ctx(Mesh, Bounds, ComputeCosNormalThreshold(NormalAlignmentToleranceDeg), MirrorTolerance);
	if (!PopulateContext(Ctx, NumSignificantPoints))
	{
		return false;
	}

	const int32 NumSig = Ctx.Sig.Num();
	const double S = FMath::Clamp(CurvatureRatioMin, UE_DOUBLE_KINDA_SMALL_NUMBER, 1.0);
	// |NSum.N| <= sin tests the same NormalAlignmentToleranceDeg angle via its sine.
	const double SinNormalThreshold = FMath::Sqrt(FMath::Max(0.0, 1.0 - Ctx.CosNormalThreshold * Ctx.CosNormalThreshold));

	// Candidate planes from vertex pairs passing curvature + normal filters, reservoir-sampled above the cap.
	TArray<FCandidatePlane> Candidates;
	Candidates.Reserve(FMath::Min((NumSig * (NumSig - 1)) / 2, CandidateReservoirSize));
	FRandomStream RandStream(CandidateReservoirSeed);
	int32 NumPairsPassed = 0;
	for (int32 i = 0; i < NumSig; ++i)
	{
		for (int32 j = i + 1; j < NumSig; ++j)
		{
			if (!CurvatureRatioPasses(Ctx.Sig[i].Kappa, Ctx.Sig[j].Kappa, S))
			{
				continue;
			}
			FVector3d Normal = Ctx.Sig[i].Pos - Ctx.Sig[j].Pos;
			if (!Normal.Normalize())
			{
				continue;
			}
			// For a true mirror pair, the normal difference is parallel to the plane normal and the sum is
			// perpendicular to it. Skip the corresponding check when the vector is degenerate (~zero).
			FVector3d NDiff = Ctx.Sig[i].Normal - Ctx.Sig[j].Normal;
			if (NDiff.Normalize() && FMath::Abs(NDiff.Dot(Normal)) < Ctx.CosNormalThreshold)
			{
				continue;
			}
			FVector3d NSum = Ctx.Sig[i].Normal + Ctx.Sig[j].Normal;
			if (NSum.Normalize() && FMath::Abs(NSum.Dot(Normal)) > SinNormalThreshold)
			{
				continue;
			}
			++NumPairsPassed;
			if (Candidates.Num() < CandidateReservoirSize)
			{
				Candidates.Add({ 0.5 * (Ctx.Sig[i].Pos + Ctx.Sig[j].Pos), Normal });
			}
			else
			{
				const int32 r = RandStream.RandHelper(NumPairsPassed);
				if (r < CandidateReservoirSize)
				{
					Candidates[r] = { 0.5 * (Ctx.Sig[i].Pos + Ctx.Sig[j].Pos), Normal };
				}
			}
		}
	}

	if (Candidates.IsEmpty())
	{
		return false;
	}

	TArray<int32> Scores;
	Scores.SetNumUninitialized(Candidates.Num());
	ParallelFor(Candidates.Num(), [&Ctx, &Candidates, &Scores](int32 c)
	{
		Scores[c] = ScorePlane(Ctx, Candidates[c].Normal, Candidates[c].Origin);
	});

	// Greedy averaging: walk top-K candidates by score, folding each into the running average only when re-scoring improves.
	TArray<int32> Order;
	Order.Reserve(Scores.Num());
	for (int32 c = 0; c < Scores.Num(); ++c)
	{
		Order.Add(c);
	}
	Algo::Sort(Order, [&Scores](int32 A, int32 B) { return Scores[A] > Scores[B]; });
	if (Scores[Order[0]] == 0)
	{
		return false;
	}

	const int32 MaxK = FMath::Min(FMath::Max(MaxTopPlanesToAverage, 1), Order.Num());
	const FCandidatePlane& Cand0 = Candidates[Order[0]];
	const FVector3d RefNormal = Cand0.Normal;
	FVector3d SumN = Cand0.Normal;
	FVector3d SumO = Cand0.Origin;
	FVector3d BestN = Cand0.Normal;
	FVector3d BestO = Cand0.Origin;
	int32 BestScore = Scores[Order[0]];
	int32 NumAveraged = 1;

	for (int32 k = 1; k < MaxK; ++k)
	{
		const FCandidatePlane& Cand = Candidates[Order[k]];
		FVector3d Nk = Cand.Normal;
		if (Nk.Dot(RefNormal) < 0)
		{
			Nk = -Nk;
		}

		// Stop the greedy average from drifting off-axis on low-signal inputs.
		if (Nk.Dot(BestN) < Ctx.CosNormalThreshold)
		{
			continue;
		}

		const FVector3d TrialSumN = SumN + Nk;
		const FVector3d TrialSumO = SumO + Cand.Origin;
		FVector3d TrialN = TrialSumN;
		if (!TrialN.Normalize())
		{
			continue;
		}
		const FVector3d TrialO = TrialSumO / static_cast<double>(NumAveraged + 1);
		const int32 TrialScore = ScorePlane(Ctx, TrialN, TrialO);
		if (TrialScore > BestScore)
		{
			BestN = TrialN;
			BestO = TrialO;
			BestScore = TrialScore;
			SumN = TrialSumN;
			SumO = TrialSumO;
			++NumAveraged;
		}
	}

	const double FinalConfidence = (NumSig > 0) ? static_cast<double>(BestScore) / static_cast<double>(NumSig) : 0.0;
	if (FinalConfidence < MinConfidence)
	{
		return false;
	}

	ResultOut.Plane = FFrame3d(CenteredPlaneOrigin(Bounds, BestN, BestO), BestN);
	ResultOut.VoteCount = BestScore;
	ResultOut.NumSignificantPointsUsed = NumSig;
	ResultOut.NumCandidatePairs = Candidates.Num();
	ResultOut.NumCandidatePairsConsidered = NumPairsPassed;
	ResultOut.NumPlanesAveraged = NumAveraged;
	ResultOut.Confidence = FinalConfidence;

	if (RefineTree)
	{
		// Reuse our already-populated search context to skip the duplicate PopulateContext that the
		// public RefinePlane would do. Refinement failure leaves ResultOut.Plane untouched.
		if (RefinePlaneImpl(*this, Ctx, *RefineTree, ResultOut.Plane, /*bLockNormal=*/false))
		{
			// Rescore so the reported stats describe the returned plane.
			// Note this may decrease score below MinConfidence, but we still accept the result since Refine
			// must have scored it as an improvement (by its own metric) to accept it.
			ResultOut.VoteCount = ScorePlane(Ctx, ResultOut.Plane.Z(), ResultOut.Plane.Origin);
			ResultOut.Confidence = static_cast<double>(ResultOut.VoteCount) / static_cast<double>(NumSig);
		}
	}
	return true;
}

bool FMeshApproximatePlanarSymmetry::FindConstrained(
	const FDynamicMesh3& Mesh,
	TArrayView<const FVector3d> ConstraintNormals,
	FResult& ResultOut,
	const FDynamicMeshAABBTree3* RefineTree) const
{
	using namespace MeshApproximatePlanarSymmetryLocals;

	ResultOut = FResult();

	if (Mesh.VertexCount() == 0 || ConstraintNormals.IsEmpty())
	{
		return false;
	}

	const FAxisAlignedBox3d Bounds = Mesh.GetBounds(true);
	if (Bounds.MaxDim() <= 0.0)
	{
		return false;
	}

	const double BboxDiag = Bounds.DiagonalLength();
	const double MirrorTolerance = ComputeMirrorTolerance(Mesh, BboxDiag, MirrorMatchDistanceRel);
	FSearchContext Ctx(Mesh, Bounds, ComputeCosNormalThreshold(NormalAlignmentToleranceDeg), MirrorTolerance);
	if (!PopulateContext(Ctx, NumSignificantPoints))
	{
		return false;
	}

	int32 BestScore = -1;
	FVector3d BestN = FVector3d::UnitX();
	FVector3d BestO = Bounds.Center();
	int32 NumNormalsTested = 0;
	for (const FVector3d& ConstraintNormal : ConstraintNormals)
	{
		FVector3d N = ConstraintNormal;
		if (!N.Normalize())
		{
			continue;
		}
		FVector3d TrialOrigin;
		int32 TrialScore;
		FindBestOffsetAlongNormal(Ctx, N, TrialOrigin, TrialScore);
		++NumNormalsTested;
		if (TrialScore > BestScore)
		{
			BestScore = TrialScore;
			BestN = N;
			BestO = TrialOrigin;
		}
	}

	// Treat all-zero scores the same as no normals tested -- nothing useful to report.
	if (BestScore <= 0)
	{
		return false;
	}

	const int32 NumSig = Ctx.Sig.Num();
	const double FinalConfidence = (NumSig > 0) ? static_cast<double>(BestScore) / static_cast<double>(NumSig) : 0.0;
	if (FinalConfidence < MinConfidence)
	{
		return false;
	}

	ResultOut.Plane = FFrame3d(CenteredPlaneOrigin(Bounds, BestN, BestO), BestN);
	ResultOut.VoteCount = BestScore;
	ResultOut.NumSignificantPointsUsed = NumSig;
	ResultOut.NumCandidatePairs = NumNormalsTested;
	ResultOut.NumCandidatePairsConsidered = NumNormalsTested;
	ResultOut.NumPlanesAveraged = 1;
	ResultOut.Confidence = FinalConfidence;

	if (RefineTree)
	{
		// Caller constrained the normal -- preserve that during refine by locking it. Reuse our
		// search context to skip the duplicate PopulateContext.
		if (RefinePlaneImpl(*this, Ctx, *RefineTree, ResultOut.Plane, /*bLockNormal=*/true))
		{
			// Rescore so the reported stats describe the returned plane.
			// Note this may decrease score below MinConfidence, but we still accept the result since Refine
			// must have scored it as an improvement (by its own metric) to accept it.
			ResultOut.VoteCount = ScorePlane(Ctx, ResultOut.Plane.Z(), ResultOut.Plane.Origin);
			ResultOut.Confidence = static_cast<double>(ResultOut.VoteCount) / static_cast<double>(NumSig);
		}
	}
	return true;
}

bool FMeshApproximatePlanarSymmetry::RefinePlane(
	const FDynamicMeshAABBTree3& Tree,
	FFrame3d& InOutPlane,
	bool bLockNormal) const
{
	using namespace MeshApproximatePlanarSymmetryLocals;

	const FDynamicMesh3* MeshPtr = Tree.GetMesh();
	if (MeshPtr == nullptr || MeshPtr->VertexCount() == 0)
	{
		return false;
	}
	const FDynamicMesh3& Mesh = *MeshPtr;
	const FAxisAlignedBox3d Bounds = Tree.GetBoundingBox();
	if (Bounds.MaxDim() <= 0.0)
	{
		return false;
	}

	const double BboxDiag = Bounds.DiagonalLength();
	const double MirrorTolerance = ComputeMirrorTolerance(Mesh, BboxDiag, MirrorMatchDistanceRel);
	FSearchContext Ctx(Mesh, Bounds, ComputeCosNormalThreshold(NormalAlignmentToleranceDeg), MirrorTolerance);
	if (!PopulateContext(Ctx, NumSignificantPoints))
	{
		return false;
	}

	return RefinePlaneImpl(*this, Ctx, Tree, InOutPlane, bLockNormal);
}

} // namespace UE::Geometry
