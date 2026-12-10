// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/Deformable/GaussSeidelCorotatedConstraints.h"

namespace Chaos::Softs
{
	// Tetrahedral constraint using Neohookean constitutive model
	// for position-based nonlinear Gauss Seidel solver [Chen et al., 2024]
	class FGaussSeidelNeohookeanTetrahedralConstraints : public FGaussSeidelCorotatedTetrahedralConstraints
	{
		typedef FGaussSeidelCorotatedTetrahedralConstraints GSBase;
		using GSBase::ParticlesPerColor;
		using GSBase::IncidentElements;
		using GSBase::IncidentElementsLocal;
		using GSBase::ParticleStartIndex;
		using GSBase::LocalNewtonTol;
		using GSBase::bDoQuasistatics;
		using GSBase::ComputeStress;
		using GSBase::ComputeHessianHelper;
		typedef FXPBDCorotatedTetrahedralConstraints Base;
		using Base::MeshConstraints;
		using Base::LambdaArray;
		using Base::Measure;
		using Base::DmInverse;
		using Base::MuElementArray;
		using Base::LambdaElementArray;
		using Base::CorotatedParams;

	public:
		CHAOS_API FGaussSeidelNeohookeanTetrahedralConstraints(
			const FSolverParticles& InParticles,
			const TArray<TVector<int32, 4>>& InMesh,
			const TArray<FSolverReal>& EMeshArray,
			const TArray<FSolverReal>& NuMeshArray,
			TArray<FSolverReal>&& AlphaJMeshArray,
			TArray<TArray<int32>>&& IncidentElementsIn,
			TArray<TArray<int32>>&& IncidentElementsLocalIn,
			const int32 ParticleStartIndexIn,
			const int32 ParticleEndIndexIn,
			const bool bDoQuasistaticsIn = false,
			const bool bDoSORIn = true,
			const FSolverReal InOmegaSOR = (FSolverReal)1.6,
			const FDeformableXPBDCorotatedParams& InParams = FDeformableXPBDCorotatedParams(),
			const FSolverReal& NuMesh = (FSolverReal).3,
			const bool bRecordMetricIn = false);

		CHAOS_API FGaussSeidelNeohookeanTetrahedralConstraints(
			const FSolverParticlesRange& InParticles,
			const TArray<TVector<int32, 4>>& InMesh,
			const TArray<FSolverReal>& EMeshArray,
			const TArray<FSolverReal>& NuMeshArray,
			TArray<FSolverReal>&& AlphaJMeshArray,
			TArray<TArray<int32>>&& IncidentElementsIn,
			TArray<TArray<int32>>&& IncidentElementsLocalIn,
			const int32 ParticleStartIndexIn,
			const int32 ParticleEndIndexIn,
			const bool bDoQuasistaticsIn = false,
			const bool bDoSORIn = true,
			const FSolverReal InOmegaSOR = (FSolverReal)1.6,
			const FDeformableXPBDCorotatedParams& InParams = FDeformableXPBDCorotatedParams(),
			const FSolverReal& NuMesh = (FSolverReal).3,
			const bool bRecordMetricIn = false);

		virtual ~FGaussSeidelNeohookeanTetrahedralConstraints() = default;

	protected:

		CHAOS_API void InitializeNeohookeanLambdas();

	};

	template <typename T, typename ParticleType>
	using FGaussSeidelNeohookeanConstraints UE_DEPRECATED(5.8, "Deprecated. this class is to be deleted, use FGaussSeidelNeohookeanTetrahedralConstraints instead") = FGaussSeidelNeohookeanTetrahedralConstraints;

}// End namespace Chaos::Softs
