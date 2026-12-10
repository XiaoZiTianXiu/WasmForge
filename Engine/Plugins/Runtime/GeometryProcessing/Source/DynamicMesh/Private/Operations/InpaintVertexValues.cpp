// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Operations/InpaintVertexValues.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "Solvers/MeshLinearization.h"
#include "Solvers/LaplacianMatrixAssembly.h"
#include "Solvers/Internal/QuadraticProgramming.h"
#include "Util/ProgressCancel.h"

using namespace UE::Geometry;

/**
 * Cached state shared across Solve() calls. The energy matrix and its factorization depend only on the
 * mesh connectivity and the fixed-vertex set, so they are built once in Precompute() and reused.
 */
struct UE::Geometry::Private::FInpaintSolverState
{
	// Linearized vertex maps: ToId() maps a linearized index back to a mesh vertex ID.
	FVertexLinearization VtxLinearization;

	// Maps a fixed mesh vertex ID to its row in the fixed-values matrix (its position within FixedIndices).
	TMap<int32, int32> VertexToFixedRow;

	// Linearized row indices of the fixed vertices, in the same order as VertexToFixedRow's rows.
	TArray<int> FixedIndices;

	// Energy Q = -L + L*(M^-1*L). Kept alive because FQuadraticProgramming stores a raw pointer to it.
	FSparseMatrixD Energy;

	// QP set up against Energy with the fixed row indices, already pre-factorized.
	TUniquePtr<FQuadraticProgramming> QP;

	// Linearized row indices of the variable (non-fixed) vertices, cached from the QP for output mapping.
	TArray<int> VariableRows;

	// Optional cancellation handle carried over from the options.
	FProgressCancel* Progress = nullptr;

	bool Cancelled() const
	{
		return Progress && Progress->Cancelled();
	}
};

FInpaintSolver::FInpaintSolver() = default;
FInpaintSolver::~FInpaintSolver() = default;

bool FInpaintSolver::IsValid() const
{
	return State.IsValid() && State->QP.IsValid();
}

bool FInpaintSolver::Precompute(const FDynamicMesh3& InMesh, TConstArrayView<int32> InFixedVertices, const FInpaintVertexValuesOptions& InOptions)
{
	State.Reset();

	if (InFixedVertices.IsEmpty())
	{
		return false;
	}

	TPimplPtr<Private::FInpaintSolverState> NewState = MakePimpl<Private::FInpaintSolverState>();
	NewState->Progress = InOptions.Progress;

	// Compute linearization so we can store constraints at linearized indices
	constexpr bool bDoNotRemapBoundary = false;
	NewState->VtxLinearization.Reset(InMesh, bDoNotRemapBoundary);
	const TArray<int32>& ToIndex = NewState->VtxLinearization.ToIndex();
	const int32 NumVerts = NewState->VtxLinearization.NumVerts();

	// Map each fixed vertex ID to its row in the FixedValues matrix (its position within FixedVertices),
	// and record the corresponding linearized row index for the solver.
	const int32 NumFixed = InFixedVertices.Num();

	NewState->VertexToFixedRow.Reserve(NumFixed);
	NewState->FixedIndices.Reserve(NumFixed);

	for (int32 Row = 0; Row < NumFixed; ++Row)
	{
		const int32 VertexID = InFixedVertices[Row];
		if (!ensure(InMesh.IsVertex(VertexID) && ToIndex.IsValidIndex(VertexID)))
		{
			return false;
		}
		NewState->VertexToFixedRow.Add(VertexID, Row);
		NewState->FixedIndices.Add(ToIndex[VertexID]);
	}

	if (NewState->Cancelled())
	{
		return false;
	}

	// Construct the cotangent Laplacian (L) and the Voronoi-mass-weighted Laplacian (M^-1*L).
	FEigenSparseMatrixAssembler CotangentAssembler(NumVerts, NumVerts);
	FEigenSparseMatrixAssembler LaplacianAssembler(NumVerts, NumVerts);

	if (InOptions.bUseIntrinsicLaplacian)
	{
		MeshDeformation::ConstructFullIDTCotangentLaplacian<double>(InMesh, NewState->VtxLinearization, CotangentAssembler,
			MeshDeformation::ECotangentWeightMode::Default,
			MeshDeformation::ECotangentAreaMode::NoArea);

		MeshDeformation::ConstructFullIDTCotangentLaplacian<double>(InMesh, NewState->VtxLinearization, LaplacianAssembler,
			MeshDeformation::ECotangentWeightMode::Default,
			MeshDeformation::ECotangentAreaMode::VoronoiArea);
	}
	else
	{
		MeshDeformation::ConstructFullCotangentLaplacian<double>(InMesh, NewState->VtxLinearization, CotangentAssembler,
			MeshDeformation::ECotangentWeightMode::Default,
			MeshDeformation::ECotangentAreaMode::NoArea);

		MeshDeformation::ConstructFullCotangentLaplacian<double>(InMesh, NewState->VtxLinearization, LaplacianAssembler,
			MeshDeformation::ECotangentWeightMode::Default,
			MeshDeformation::ECotangentAreaMode::VoronoiArea);
	}

	FSparseMatrixD CotangentMatrix, MassCotangentMatrix;
	CotangentAssembler.ExtractResult(CotangentMatrix);
	LaplacianAssembler.ExtractResult(MassCotangentMatrix);

	if (NewState->Cancelled())
	{
		return false;
	}

	// Energy Q = -L + L*(M^-1*L)
	NewState->Energy = -1 * CotangentMatrix + CotangentMatrix * MassCotangentMatrix;

	// Pre-factorize the QP against the fixed row indices. The factorization depends only on the energy
	// matrix and which rows are fixed, so it is computed once here and reused by every Solve() call.
	// SetFixedConstraints needs a values matrix sized to the fixed rows so a zero placeholder is enough to
	// register the row indices for PreFactorize() since the actual values are supplied per-solve.
	FSparseMatrixD PlaceholderValues;
	PlaceholderValues.resize(NumFixed, 1);

	NewState->QP = MakeUnique<FQuadraticProgramming>(&NewState->Energy, nullptr);
	NewState->QP->SetEnableParallelization(InOptions.bUseParallel);
	if (!NewState->QP->SetFixedConstraints(&NewState->FixedIndices, &PlaceholderValues) || !NewState->QP->PreFactorize())
	{
		return false;
	}

	NewState->VariableRows = NewState->QP->GetVariableRowIndices();
	checkSlow((NewState->VariableRows.Num() + NewState->FixedIndices.Num()) == NewState->Energy.rows());

	if (NewState->Cancelled())
	{
		return false;
	}

	State = MoveTemp(NewState);
	return true;
}

bool FInpaintSolver::Solve(
	const int32 InNumChannels,
	TConstArrayView<FInpaintVertexValueEntry> InFixedValues,
	TArray<FInpaintVertexValueEntry>& OutValues) const
{
	OutValues.Reset();

	if (!IsValid() || InNumChannels < 1)
	{
		return false;
	}

	const int32 NumFixed = State->FixedIndices.Num();

	// Assemble the sparse matrix of known values: NumFixed rows (one per fixed vertex) by NumChannels columns.
	FSparseMatrixD FixedValuesMatrix;
	FixedValuesMatrix.resize(NumFixed, InNumChannels);

	{
		std::vector<Eigen::Triplet<FSparseMatrixD::Scalar>> Triplets;
		Triplets.reserve(InFixedValues.Num());

		for (const FInpaintVertexValueEntry& Entry : InFixedValues)
		{
			const int32* RowPtr = State->VertexToFixedRow.Find(Entry.VertexID);
			if (!ensure(RowPtr != nullptr) || !ensure(Entry.Channel >= 0 && Entry.Channel < InNumChannels))
			{
				continue;
			}
			Triplets.emplace_back(*RowPtr, Entry.Channel, Entry.Value);
		}

		FixedValuesMatrix.setFromTriplets(Triplets.begin(), Triplets.end());
	}

	if (State->Cancelled())
	{
		return false;
	}

	// Update the fixed values only. PreFactorize() does not need to run again because only the values of
	// the fixed constraints changed, not which rows are fixed.
	if (!State->QP->SetFixedConstraints(&State->FixedIndices, &FixedValuesMatrix))
	{
		return false;
	}

	constexpr bool bVariablesOnly = true;
	FSparseMatrixD SolvedValues;
	if (!State->QP->Solve(SolvedValues, bVariablesOnly, KINDA_SMALL_NUMBER) || State->Cancelled())
	{
		return false;
	}

	const TArray<int32>& ToMeshV = State->VtxLinearization.ToId();

	// Transpose so each column holds all channels for a single (variable) vertex: iterating columns of a
	// column-major matrix is efficient, iterating rows is not.
	const FSparseMatrixD SolvedTransposed = SolvedValues.transpose();
	OutValues.Reserve(static_cast<int32>(SolvedTransposed.nonZeros()));
	
	for (int32 ColIdx = 0; ColIdx < SolvedTransposed.outerSize(); ++ColIdx)
	{
		const int32 VertexIDLinearized = State->VariableRows[ColIdx];	// linearized vertex ID (matrix row) of this variable
		const int32 VertexID = ToMeshV[VertexIDLinearized];
		for (FSparseMatrixD::InnerIterator Itr(SolvedTransposed, ColIdx); Itr; ++Itr)
		{
			FInpaintVertexValueEntry& Out = OutValues.AddDefaulted_GetRef();
			Out.VertexID = VertexID;
			Out.Channel = static_cast<int32>(Itr.row());
			Out.Value = Itr.value();
		}
	}

	return true;
}

bool UE::Geometry::InpaintVertexValues(
	const FDynamicMesh3& InMesh,
	const int32 InNumChannels,
	TConstArrayView<int32> InFixedVertices,
	TConstArrayView<FInpaintVertexValueEntry> InFixedValues,
	const FInpaintVertexValuesOptions& InOptions,
	TArray<FInpaintVertexValueEntry>& OutValues)
{
	OutValues.Reset();
	if (InNumChannels < 1 || InFixedVertices.IsEmpty())
	{
		return false;
	}

	FInpaintSolver Solver;
	return Solver.Precompute(InMesh, InFixedVertices, InOptions)
		&& Solver.Solve(InNumChannels, InFixedValues, OutValues);
}
