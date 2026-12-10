// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GeometryCollection/GeometryCollection.h"
#include "GeometryCollection/ManagedArrayAccessor.h"
#include "GeometryCollection/ManagedArrayCollection.h"
#include "GeometryCollection/Facades/CollectionSelectionFacade.h"

namespace Chaos
{
	class FLinearCurve;
}

namespace GeometryCollection::Facades
{
	//Activation data for each muscle
	struct FMuscleActivationData
	{
		int32 GeometryGroupIndex; //Geometry group index of the muscle
		TArray<int32> MuscleActivationElement; //Contractible tetrahedra
		FIntVector2 OriginInsertionPair; //Muscle origin point and insertion point (to determine muscle length)
		float OriginInsertionRestLength; //Muscle origin-insertion rest length
		TArray<Chaos::PMatrix33d> FiberDirectionMatrix; //Per-element fiber direction orthogonal matrix: [v, w1, w2], v is the fiber direction
		TArray<float> ContractionVolumeScale; // Per-element volume scale for muscle contraction. Muscles gain volume during contraction if > 1. Volume-preserving if 1.
		float FiberLengthRatioAtMaxActivation = 0.5f; // How much muscle fibers shorten at max activation 1. A smaller value means more contraction in the fiber direction.
		float MuscleLengthRatioThresholdForMaxActivation = 0.75f; // Muscle length ratio (defined by origin-insertion distance) below this threshold is considered to reach max activation 1.
		float InflationVolumeScale = 1.f; // Increases muscle rest volume if > 1 and decreases muscle rest volume if < 1.
		float PeakIsometricTension = 1.f; // Peak isometric tension of the whole muscle, distributed across its fiber streamlines for inverse activation.
	};

	// One fiber streamline (a line of action) for inverse muscle activation, stored flat across all muscles.
	struct FMuscleStreamlineData
	{
		int32 MuscleIndex = INDEX_NONE; // Owning muscle (index into the MuscleActivation group).
		float RestLength = 0.f; // Streamline length in the A-pose, used to normalize current length.
		TArray<FVector3f> Points; // Rest-space polyline points from origin to insertion.
	};
	
	class FMuscleActivationFacade
	{
	public:

		static CHAOS_API const FName GroupName;
		static CHAOS_API const FName GeometryGroupIndex;
		static CHAOS_API const FName MuscleActivationElement;
		static CHAOS_API const FName OriginInsertionPair;
		static CHAOS_API const FName OriginInsertionRestLength;
		static CHAOS_API const FName FiberDirectionMatrix;
		static CHAOS_API const FName ContractionVolumeScale;
		static CHAOS_API const FName FiberLengthRatioAtMaxActivation;
		static CHAOS_API const FName MuscleLengthRatioThresholdForMaxActivation;
		static CHAOS_API const FName InflationVolumeScale;
		static CHAOS_API const FName PeakIsometricTension;
		static CHAOS_API const FName MuscleActivationCurveName;
		static CHAOS_API const FName LengthActivationCurve;

		// Flat per-fiber-streamline group (for inverse muscle activation): one element per streamline across all muscles.
		static CHAOS_API const FName StreamlineGroupName;
		static CHAOS_API const FName StreamlineMuscleIndex;
		static CHAOS_API const FName StreamlineRestLength;
		static CHAOS_API const FName StreamlinePointStart;
		static CHAOS_API const FName StreamlinePointCount;
		// Flat per-streamline-point group: rest-space points referenced by the streamline group via start/count.
		static CHAOS_API const FName StreamlinePointGroupName;
		static CHAOS_API const FName StreamlinePointPosition;
		// MeshId under which the streamline-point tetrahedral bindings are stored (written by ComputeFiberStreamline, read by the inverse-activation solve).
		static CHAOS_API const FName StreamlineBindingsMeshId;

		CHAOS_API FMuscleActivationFacade(FManagedArrayCollection& InCollection);
		CHAOS_API FMuscleActivationFacade(const FManagedArrayCollection& InCollection);

		/** Create the facade attributes. */
		CHAOS_API void DefineSchema();

		/** Is the facade defined constant. */
		bool IsConst() const { return Collection == nullptr; }

		/** Is the Facade defined on the collection? */
		CHAOS_API bool IsValid() const;

		//
		//  Skeletal Mesh Bone Bindings
		//
		CHAOS_API int32 AddMuscleActivationData(const FMuscleActivationData& InputData);
		CHAOS_API bool UpdateMuscleActivationData(const int32 DataIndex, const FMuscleActivationData& InputData);
		CHAOS_API FMuscleActivationData GetMuscleActivationData(const int32 DataIndex) const;
		bool IsValidGeometryIndex(const int32 Index) const { return 0 <= Index && Index < ConstCollection.NumElements(FGeometryCollection::GeometryGroup); };
		bool IsValidElementIndex(const int32 Index) const { return 0 <= Index && Index < ConstCollection.NumElements("Tetrahedral"); };
		int32 NumMuscles() const { return MuscleActivationElementAttribute.Num(); }
		bool IsValidMuscleIndex(const int32 Index) const { return 0 <= Index && Index < NumMuscles(); };
		CHAOS_API int32 MuscleVertexOffset(const int32 MuscleIndex) const;
		CHAOS_API int32 NumMuscleVertices(const int32 MuscleIndex) const;
		CHAOS_API FString FindMuscleName(const int32 MuscleIndex) const;
		// Returns the animation curve name driving this muscle, or an empty string when no curve is assigned.
		CHAOS_API FString FindMuscleCurveName(const int32 MuscleIndex) const;
		CHAOS_API int32 FindMuscleIndexByName(const FString MuscleName) const;
		CHAOS_API int32 FindMuscleGeometryIndex(const int32 MuscleIndex) const;
		CHAOS_API int32 RemoveInvalidMuscles();
		CHAOS_API bool SetUpMuscleActivation(const TArray<int32>& Origin, const TArray<int32>& Insertion, float ContractionVolumeScale = 1.f);
		CHAOS_API void UpdateGlobalMuscleActivationParameters(
			float InGlobalContractionVolumeScale,
			float InGlobalFiberLengthRatioAtMaxActivation,
			float InGlobalMuscleLengthRatioThresholdForMaxActivation,
			float InGlobalInflationVolumeScale);
		CHAOS_API bool UpdateMuscleActivationParameters(
			int32 MuscleIndex,
			float InContractionVolumeScale,
			float InFiberLengthRatioAtMaxActivation,
			float InMuscleLengthRatioThresholdForMaxActivation,
			float InInflationVolumeScale);
		CHAOS_API void UpdateGlobalLengthActivationCurve(const Chaos::FLinearCurve& InGlobalLengthActivationCurve);
		CHAOS_API void UpdateLengthActivationCurve(int32 MuscleIndex, const Chaos::FLinearCurve& InLengthActivationCurve);
		CHAOS_API Chaos::FLinearCurve GetLengthActivationCurve(int32 MuscleIndex) const;
		CHAOS_API void UpdateGlobalPeakIsometricTension(float InGlobalPeakIsometricTension);
		CHAOS_API bool UpdatePeakIsometricTension(int32 MuscleIndex, float InPeakIsometricTension);
		CHAOS_API float GetPeakIsometricTension(int32 MuscleIndex) const;
		// Builds fiber streamlines and stores them flat in the Streamline/StreamlinePoint groups, returning the flat per-streamline data (e.g. for tet-binding generation).
		CHAOS_API TArray<FMuscleStreamlineData> BuildStreamlines(const TArray<int32>& Origin, const TArray<int32>& Insertion,
			 int32 NumLinesMultiplier, int32 MaxStreamlineIterations, int32 MaxPointsPerLine);
		int32 NumStreamlines() const { return StreamlineMuscleIndexAttribute.Num(); }
		bool IsValidStreamlineIndex(const int32 Index) const { return 0 <= Index && Index < NumStreamlines(); }
		CHAOS_API FMuscleStreamlineData GetStreamlineData(int32 StreamlineIndex) const;
		// Flat positions of every streamline point across all muscles, in StreamlinePoint group order (matches the StreamlinePointStart/Count indexing).
		CHAOS_API TArray<FVector3f> GetAllStreamlinePoints() const;
		CHAOS_API int32 AssignCurveName(const FString& CurveName, const FString& MuscleName);
		CHAOS_API TArray<int32> FindMuscleIndexByCurveName(const FString& CurveName) const;
	private:
		const FManagedArrayCollection& ConstCollection;
		FManagedArrayCollection* Collection = nullptr;
		TManagedArrayAccessor<int32> GeometryGroupIndexAttribute;
		TManagedArrayAccessor<TArray<int32>> MuscleActivationElementAttribute;
		TManagedArrayAccessor<FIntVector2> OriginInsertionPairAttribute;
		TManagedArrayAccessor<float> OriginInsertionRestLengthAttribute;
		TManagedArrayAccessor<TArray<Chaos::PMatrix33d>> FiberDirectionMatrixAttribute;
		TManagedArrayAccessor<TArray<float>> ContractionVolumeScaleAttribute;
		TManagedArrayAccessor<float> FiberLengthRatioAtMaxActivationAttribute;
		TManagedArrayAccessor<float> MuscleLengthRatioThresholdForMaxActivationAttribute;
		TManagedArrayAccessor<float> InflationVolumeScaleAttribute;
		TManagedArrayAccessor<float> PeakIsometricTensionAttribute;
		TManagedArrayAccessor<FString> MuscleActivationCurveNameAttribute;
		TManagedArrayAccessor<Chaos::FLinearCurve> LengthActivationCurveAttribute;
		// Flat per-streamline attributes (Streamline group).
		TManagedArrayAccessor<int32> StreamlineMuscleIndexAttribute;
		TManagedArrayAccessor<float> StreamlineRestLengthAttribute;
		TManagedArrayAccessor<int32> StreamlinePointStartAttribute;
		TManagedArrayAccessor<int32> StreamlinePointCountAttribute;
		// Flat per-streamline-point attribute (StreamlinePoint group).
		TManagedArrayAccessor<FVector3f> StreamlinePointPositionAttribute;
	};
}
