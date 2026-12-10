// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MatrixSolver.h"

namespace UE
{
namespace Geometry
{

IMatrixSolverBase::~IMatrixSolverBase() {};
IIterativeMatrixSolverBase::~IIterativeMatrixSolverBase() {};

TUniquePtr<IMatrixSolverBase> ConstructMatrixSolver(const EMatrixSolverType& MatrixSolverType)
{
	TUniquePtr<IMatrixSolverBase> ResultPtr;

	switch (MatrixSolverType)
	{
	default:

	case  EMatrixSolverType::LU:
		ResultPtr.Reset(new FLUMatrixSolver());
		break;
	case EMatrixSolverType::QR:
		ResultPtr.Reset(new FQRMatrixSolver());
		break;
	case EMatrixSolverType::PCG:
		ResultPtr.Reset(new FPCGMatrixSolver());
		break;	
	case EMatrixSolverType::BICGSTAB:
		ResultPtr.Reset(new FBiCGMatrixSolver());
		break;
#ifndef EIGEN_MPL2_ONLY
	case EMatrixSolverType::LDLT:
		ResultPtr.Reset(new FLDLTMatrixSolver());
		break;
#endif
	case EMatrixSolverType::FastestPSD:
		#ifndef EIGEN_MPL2_ONLY
			ResultPtr.Reset(new FLDLTMatrixSolver());
		#else
			ResultPtr.Reset(new FLUMatrixSolver());
		#endif
		break;
	}

	return ResultPtr;
}

}
}