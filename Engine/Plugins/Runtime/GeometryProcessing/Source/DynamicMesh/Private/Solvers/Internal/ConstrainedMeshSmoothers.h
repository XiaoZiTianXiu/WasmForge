// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DynamicMesh/DynamicMesh3.h"

#include "ConstrainedMeshDeformationSolver.h"


namespace UE
{
namespace Geometry
{


/**
 * FConstrainedMeshDeformer solves implicit mesh smoothing problems with arbitrary position constraints.
 * A direct solver is used, currently LU decomposition.
 *
 * Boundary vertices are fixed to their input positions.
 */
class FBiHarmonicMeshSmoother : public FConstrainedMeshDeformationSolver
{
public:
	typedef FConstrainedMeshDeformationSolver         MyBaseType;

	FBiHarmonicMeshSmoother(const FDynamicMesh3& DynamicMesh, const ELaplacianWeightScheme Scheme) :
		MyBaseType(DynamicMesh, Scheme, EMatrixSolverType::LU)
	{}

	bool Deform(TArray<FVector3d>& UpdatedPositions) override
	{
		return	ComputeSmoothedMeshPositions(UpdatedPositions);
	}

	// (Direct) Solve the constrained system and populate the UpdatedPositions with the result 
	bool ComputeSmoothedMeshPositions(TArray<FVector3d>& UpdatedPositions);

};





/**
 * FConstrainedMeshDeformer solves implicit mesh smoothing problems with arbitrary position constraints.
 * An iterative Conjugate Gradient solver is used to compute the solution.
 *
 * Boundary vertices are fixed to their input positions.
 */
class FCGBiHarmonicMeshSmoother : public FConstrainedMeshDeformationSolver
{
public:
	typedef FConstrainedMeshDeformationSolver      MyBaseType;

	FCGBiHarmonicMeshSmoother(const FDynamicMesh3& DynamicMesh, const ELaplacianWeightScheme Scheme) :
		MyBaseType(DynamicMesh, Scheme, EMatrixSolverType::BICGSTAB)
	{}

	bool Deform(TArray<FVector3d>& UpdatedPositions) override
	{
		return	ComputeSmoothedMeshPositions(UpdatedPositions);
	}

	// (Iterative) Solve the constrained system and populate the UpdatedPositions with the result 
	bool ComputeSmoothedMeshPositions(TArray<FVector3d>& UpdatedPositions);

};


} // end namespace UE::Geometry
} // end namespace UE