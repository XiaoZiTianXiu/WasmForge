// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/CollectionEmbeddedSpringConstraintFacade.h"
#include "Chaos/GraphColoring.h"
#include "Chaos/XPBDSpringConstraints.h"
#include "Chaos/PBDFlatWeightMap.h"
#include "Chaos/SoftsSpring.h"
#include "Containers/Array.h"

namespace Chaos
{
	class FDebugDrawHandle;
}
struct FDeformableDebugDrawParams;

namespace Chaos::Softs
{
	template<int32 Source, int32 Target>
	struct TIsXPBDEmbeddedSpringSizePrecompiled
	{
		static constexpr bool Value = false;
	};
	template<>
	struct TIsXPBDEmbeddedSpringSizePrecompiled<1, 1>
	{
		static constexpr bool Value = true;
	};
	template<>
	struct TIsXPBDEmbeddedSpringSizePrecompiled<1, 3>
	{
		static constexpr bool Value = true;
	};
	template<>
	struct TIsXPBDEmbeddedSpringSizePrecompiled<3, 3>
	{
		static constexpr bool Value = true;
	};

	template <int32 Source, int32 Target>
	class TXPBDEmbeddedSpringConstraints
	{
	public:
		static constexpr FSolverReal MinStiffness = (FSolverReal)0;
		static constexpr FSolverReal MaxStiffness = (FSolverReal)UE_BIG_NUMBER;
		static constexpr FSolverReal SoftMaxStiffness = (FSolverReal)1e14; // Stiffnesses greater than this will be treated as "hard" PBD constraints
		static constexpr FSolverReal MinDampingRatio = (FSolverReal)0.;
		static constexpr FSolverReal MaxDampingRatio = (FSolverReal)1000.;
		static constexpr int32 N = Source + Target;
		static constexpr bool bCanUseISPC = INTEL_ISPC && TIsXPBDEmbeddedSpringSizePrecompiled<Source, Target>::Value;

		TXPBDEmbeddedSpringConstraints(
			const FSolverParticlesRange& Particles,
			const TConstArrayView<TArray<int32>>& InSourceIndices,
			const TConstArrayView<TArray<FRealSingle>>& InSourceWeights,
			const TConstArrayView<TArray<int32>>& InTargetIndices,
			const TConstArrayView<TArray<FRealSingle>>& InTargetWeights,
			const TConstArrayView<FRealSingle>& InSpringLengths,
			const TConstArrayView<FRealSingle>& InExtensionStiffnessMultipliers,
			const TConstArrayView<FRealSingle>& InCompressionStiffnessMultipliers,
			const TConstArrayView<FRealSingle>& InDampingMultipliers,
			const FSolverVec2& InExtensionStiffness,
			const FSolverVec2& InCompressionStiffness,
			const FSolverVec2& InDampingRatio);

		virtual ~TXPBDEmbeddedSpringConstraints() = default;

		CHAOS_API void Init();

		void ApplyProperties(const FSolverReal /*Dt*/, const int32 /*NumIterations*/)
		{
		}

		CHAOS_API void Apply(FSolverParticlesRange& Particles, const FSolverReal Dt) const;

		const TArray<TVector<int32, N>>& GetConstraints() const
		{
			return Constraints;
		}
		const TArray<TVector<FSolverReal, N>>& GetWeights() const
		{
			return Weights;
		}
		const TArray<FSolverReal>& GetSpringLengths() const
		{
			return SpringLengths;
		}
		FSolverReal GetExtensionStiffness(const int32 ConstraintIndex) const
		{
			return ExtensionStiffness.GetValue(ConstraintIndex);
		}
		FSolverReal GetCompressionStiffness(const int32 ConstraintIndex) const
		{
			return CompressionStiffness.GetValue(ConstraintIndex);
		}

#if CHAOS_DEBUG_DRAW
		CHAOS_API void DebugDraw(const FSolverParticlesRange& Particles, const Chaos::FDebugDrawHandle& Handle, const FDeformableDebugDrawParams& Params) const;
#endif

	private:

		void InitColorAndRemap(const FSolverParticlesRange& Particles);

#if INTEL_ISPC
		void InitColor(const FSolverParticlesRange& Particles);
		CHAOS_API void ApplyISPC(FSolverParticlesRange& Particles, const FSolverReal Dt) const;
#endif
		void ApplyInternal(FSolverParticlesRange& Particles, const FSolverReal Dt) const;

		TArray<TVector<int32, N>> Constraints;
		TArray<TVector<FSolverReal, N>> Weights; // Weights for Targets are -TargetWeight
		TArray<FSolverReal> SpringLengths;

		TArray<int32> OrigMapToReordered; // Constraints can be trimmed and reordered for coloring.

		mutable TArray<FSolverReal> Lambdas;
		mutable TArray<FSolverReal> LambdasDamping;
		TArray<int32> ConstraintsPerColorStartIndex; // Constraints are ordered so each batch is contiguous. This is ColorNum + 1 length so it can be used as start and end.

	protected:
		FPBDFlatWeightMap ExtensionStiffness;
		FPBDFlatWeightMap CompressionStiffness;
		FPBDFlatWeightMap DampingRatio;
	};

	class FXPBDVertexConstraints : public TXPBDEmbeddedSpringConstraints<1, 1>
	{
	public:
		static constexpr FSolverReal DefaultStiffness = (FSolverReal)100.;
		static constexpr FSolverReal DefaultDamping = (FSolverReal)1.;

		static bool IsEnabled(const FCollectionPropertyConstFacade& PropertyCollection)
		{
			return IsVertexSpringExtensionStiffnessEnabled(PropertyCollection, false);
		}

		CHAOS_API FXPBDVertexConstraints(
			const FSolverParticlesRange& Particles,
			const FCollectionPropertyConstFacade& PropertyCollection,
			const FEmbeddedSpringConstraintFacade& SpringConstraintFacade
		);

		CHAOS_API void SetProperties(const FCollectionPropertyConstFacade& PropertyCollection);
	
	private:
		UE_CHAOS_DECLARE_PROPERTYCOLLECTION_NAME(VertexSpringExtensionStiffness, float);
		UE_CHAOS_DECLARE_PROPERTYCOLLECTION_NAME(VertexSpringCompressionStiffness, float);
		UE_CHAOS_DECLARE_PROPERTYCOLLECTION_NAME(VertexSpringDamping, float);
	};

	class FXPBDVertexFaceConstraints : public TXPBDEmbeddedSpringConstraints<1, 3>
	{
	public:
		static constexpr FSolverReal DefaultStiffness = (FSolverReal)100.;
		static constexpr FSolverReal DefaultDamping = (FSolverReal)1.;

		static bool IsEnabled(const FCollectionPropertyConstFacade& PropertyCollection)
		{
			return IsVertexFaceSpringExtensionStiffnessEnabled(PropertyCollection, false);
		}

		CHAOS_API FXPBDVertexFaceConstraints(
			const FSolverParticlesRange& Particles,
			const FCollectionPropertyConstFacade& PropertyCollection,
			const FEmbeddedSpringConstraintFacade& SpringConstraintFacade
		);

		CHAOS_API void SetProperties(const FCollectionPropertyConstFacade& PropertyCollection);

	private:
		UE_CHAOS_DECLARE_PROPERTYCOLLECTION_NAME(VertexFaceSpringExtensionStiffness, float);
		UE_CHAOS_DECLARE_PROPERTYCOLLECTION_NAME(VertexFaceSpringCompressionStiffness, float);
		UE_CHAOS_DECLARE_PROPERTYCOLLECTION_NAME(VertexFaceSpringDamping, float);
	};

	class FXPBDFaceConstraints : public TXPBDEmbeddedSpringConstraints<3, 3>
	{
	public:
		static constexpr FSolverReal DefaultStiffness = (FSolverReal)100.;
		static constexpr FSolverReal DefaultDamping = (FSolverReal)1.;

		static bool IsEnabled(const FCollectionPropertyConstFacade& PropertyCollection)
		{
			return IsFaceSpringExtensionStiffnessEnabled(PropertyCollection, false);
		}

		CHAOS_API FXPBDFaceConstraints(
			const FSolverParticlesRange& Particles,
			const FCollectionPropertyConstFacade& PropertyCollection,
			const FEmbeddedSpringConstraintFacade& SpringConstraintFacade
		);

		CHAOS_API void SetProperties(const FCollectionPropertyConstFacade& PropertyCollection);

	private:
		UE_CHAOS_DECLARE_PROPERTYCOLLECTION_NAME(FaceSpringExtensionStiffness, float);
		UE_CHAOS_DECLARE_PROPERTYCOLLECTION_NAME(FaceSpringCompressionStiffness, float);
		UE_CHAOS_DECLARE_PROPERTYCOLLECTION_NAME(FaceSpringDamping, float);
	};
}  // End namespace Chaos::Softs

