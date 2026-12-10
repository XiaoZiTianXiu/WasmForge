// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/Curve.h"
#include "Chaos/PBDSoftsEvolutionFwd.h"
#include "GeometryCollection/Facades/CollectionMuscleActivationFacade.h"

namespace Chaos::Softs
{
	class FXPBDCorotatedTetrahedralConstraints;

	typedef GeometryCollection::Facades::FMuscleActivationFacade Facade;
	typedef GeometryCollection::Facades::FMuscleActivationData Data;

	// Stores data for muscle activation and apply rest volume changes to tetrahedral constraints
	class FMuscleActivationTetrahedralConstraints
	{
	public:
		FMuscleActivationTetrahedralConstraints(){}

		virtual ~FMuscleActivationTetrahedralConstraints() = default;

		// Legacy variant: applies VertexOffset to OriginInsertionPair and ElementOffset to MuscleActivationElement so that UpdateLengthBasedMuscleActivation(FSolverParticles) can read globals.
		CHAOS_API void AddMuscles(const FSolverParticles& RestParticles, const Facade& FMuscleActivation, int32 VertexOffset = 0, int32 ElementOffset = 0);

		// Range-native overload that stores collection-local indices in OriginInsertionPair for use with UpdateLengthBasedMuscleActivation(FSolverParticlesRange).
		CHAOS_API void AddMuscles(const FSolverParticlesRange& RestParticles, const Facade& FMuscleActivation);

		// Range-native overload reading Range.P(localIdx) where OriginInsertionPair must hold local indices (Range adds Offset internally).
		CHAOS_API void UpdateLengthBasedMuscleActivation(const FSolverParticlesRange& InParticles);

		CHAOS_API void UpdateLengthBasedMuscleActivation(const FSolverParticles& InParticles);

		CHAOS_API void ApplyMuscleActivation(FXPBDCorotatedTetrahedralConstraints& Constraints) const;

		CHAOS_API void ApplyInflationVolumeScale(FXPBDCorotatedTetrahedralConstraints& Constraints) const;

		int32 NumMuscles() { return MuscleActivationElement.Num(); };
		int32 GetMuscleVertexOffset(int32 MuscleIndex) { return MuscleVertexOffset[MuscleIndex]; };
		int32 GetMuscleVertexCount(int32 MuscleIndex) { return MuscleVertexCount[MuscleIndex]; };

		/* returns muscle activation of the specified muscle */
		FSolverReal GetMuscleActivation(int32 MuscleIndex) const { 
			if (MuscleActivation.IsValidIndex(MuscleIndex))
			{
				return MuscleActivation[MuscleIndex];
			}
			return FSolverReal(0);  
		};

		/* Sets muscle activation of the specified muscle and returns bool for success*/
		bool SetMuscleActivation(int32 MuscleIndex, FSolverReal InMuscleActivation)
		{
			if (MuscleActivation.IsValidIndex(MuscleIndex))
			{
				MuscleActivation[MuscleIndex] = FMath::Clamp(InMuscleActivation, FSolverReal(0), FSolverReal(1));
				return true;
			}
			return false;
		};

	private:	
		TArray<TArray<int32>> MuscleActivationElement;
		TArray<FIntVector2> OriginInsertionPair;
		TArray<FSolverReal> MuscleRestLength;
		TArray<FSolverReal> MuscleActivation;
		TArray<TArray<Chaos::PMatrix33d>> FiberDirectionMatrix;
		TArray<TArray<FSolverReal>> ContractionVolumeScale;
		TArray<FSolverReal> FiberLengthRatioAtMaxActivation;
		TArray<FSolverReal> MuscleLengthRatioThresholdForMaxActivation;
		TArray<FSolverReal> InflationVolumeScale;
		TArray<Chaos::FLinearCurve> LengthActivationCurves;
		TArray<int32> MuscleVertexOffset;
		TArray<int32> MuscleVertexCount;
	};

	template <typename T, typename ParticleType>
	using FMuscleActivationConstraints UE_DEPRECATED(5.8, "Deprecated. this class is to be deleted, use FMuscleActivationTetrahedralConstraints instead") = FMuscleActivationTetrahedralConstraints;

}// End namespace Chaos::Softs
