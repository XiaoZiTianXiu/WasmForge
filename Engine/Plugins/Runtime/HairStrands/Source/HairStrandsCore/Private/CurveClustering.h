// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Async/ParallelFor.h"

///////////////////////////////////////////////////////////////////////////////////////////////////
// config

#define USE_PARALLEL_FOR 1
#define USE_PARTIAL_SNAP 1

///////////////////////////////////////////////////////////////////////////////////////////////////
// macros

#if USE_PARALLEL_FOR
#define PARALLEL_FOR_BEGIN(Num, Idx) ParallelFor(Num, [&](uint32 Idx)
#define PARALLEL_FOR_END );
#else
#define PARALLEL_FOR_BEGIN(Num, Idx) for (uint32 Idx = 0; Idx != Num; Idx++)
#define PARALLEL_FOR_END
#endif

///////////////////////////////////////////////////////////////////////////////////////////////////
// logcat.

DECLARE_LOG_CATEGORY_EXTERN(CurveClustering, Log, All)
#define LOG(Msg, ...) UE_LOG(CurveClustering, Log, TEXT(Msg) __VA_OPT__(,) __VA_ARGS__)

///////////////////////////////////////////////////////////////////////////////////////////////////
// curve clustering inputs

struct FCurveData
{
	uint32				NumCurves;			// num. curves
	uint32				NumCurveVertices;	// num. vertices per curve

	uint32				StrideCurve;		// configurable (to support both sequential and interleaved curve data)
	uint32				StrideCurveVertex;	// configurable (to support both sequential and interleaved curve data)

	TArray<FVector3f>	CurvePosition;		// [curve_j * StrideCurve + vertex_k * StrideCurveVertex] -> curve position
	TArray<float>		CurveLength;		// [curve_j] -> curve length
	TArray<float>		CurveRadius;		// [curve_j] -> curve radius
};

///////////////////////////////////////////////////////////////////////////////////////////////////
// curve clustering outputs

struct FClusterData
{
	struct FLimits
	{
		float LengthMin;
		float LengthMax;
		float RadiusMin;
		float RadiusMax;
	};

	uint32				NumCurves;			// num. curves (in input)
	uint32				NumCurveVertices;	// num. vertices per curve

	uint32				NumClusters;		// num. clusters (all levels)

	TArray<FVector3f>	ClusterCentroid;	// [cluster_i * NumCurveVertices + vertex_k] -> cluster centroid
	TArray<uint32>		ClusterPopulation;	// [cluster_i] -> cluster population (num. curves in cluster)
	TArray<float>		ClusterRadius;		// [cluster_i] -> cluster radius (approximate, conservative)
	TArray<FLimits>		ClusterLimits;		// [cluster_i] -> cluster curve limits (inclusive min-max)
	TArray<float>		ClusterVolume;		// [cluster_i] -> cluster curve volume (inclusive sum)
	TArray<uint32>		ClusterPrimary;		// [cluster_i] -> cluster primary curve index
	TArray<float>		ClusterPrimaryW;	// [cluster_i] -> cluster primary curve volume multiplier (relative aggregate volume of all curves in cluster and child clusters, i.e. 1.0 in leaf clusters)

	TArray<uint32>		ClusterDepth;		// [cluster_i] -> cluster insertion depth
	TArray<uint32>		ClusterParent;		// [cluster_i] -> cluster parent index (-1 if root)
	TArray<uint32>		ClusterChild0;		// [cluster_i] -> cluster child index 0 (first)
	TArray<uint32>		ClusterChildN;		// [cluster_i] -> cluster child index N (after last)

	TArray<uint32>		ClusterCurveMap;	// [*] -> curve index
	TArray<uint32>		ClusterCurveInd0;	// [cluster_i] -> (indirect) cluster curve index 0 (first)
	TArray<uint32>		ClusterCurveIndN;	// [cluster_i] -> (indirect) cluster curve index N (after last)

	uint32				NumLevels;			// num. levels

	TArray<uint32>		LevelClusterMap;	// [*] -> cluster index
	TArray<uint32>		LevelClusterInd0;	// [level_m] -> (indirect) level cluster index 0 (first)
	TArray<uint32>		LevelClusterIndN;	// [level_m] -> (indirect) level cluster index N (after last)
};

struct FClusterDataEx
{
	uint32				NumCurves;
	uint32				NumLevels;
	
	TArray<uint32>		LevelCurveCluster;	// [level_m * NumCurves + curve_j] -> curve cluster index
	TArray<uint32>		LevelCurvePrimary;	// [level_m * NumCurves + curve_j] -> curve primary curve index (might be itself)
	TArray<float>		LevelCurveVolumeW;	// [level_m * NumCurves + curve_j] -> curve volume multiplier at lower level boundary (i.e. primary curve accumulates, non-primary curves dissolve)
};

///////////////////////////////////////////////////////////////////////////////////////////////////
// utility vector ops

struct FStridedVectorOps
{
	uint32 Length;
	uint32 StrideA;
	uint32 StrideB;

	// A <op> B
	inline void Set(FVector3f* A, const FVector3f* B) { for (uint32 k = 0; k != Length; k++) A[k * StrideA]  = B[k * StrideB]; }
	inline void Add(FVector3f* A, const FVector3f* B) { for (uint32 k = 0; k != Length; k++) A[k * StrideA] += B[k * StrideB]; }
	inline void Mul(FVector3f* A, const FVector3f* B) { for (uint32 k = 0; k != Length; k++) A[k * StrideA] *= B[k * StrideB]; }
	inline void Div(FVector3f* A, const FVector3f* B) { for (uint32 k = 0; k != Length; k++) A[k * StrideA] /= B[k * StrideB]; }

	// A <op> scalar
	inline void Set(FVector3f* A, float s) { for (uint32 k = 0; k != Length; k++) A[k * StrideA]  = FVector3f(s); }
	inline void Add(FVector3f* A, float s) { for (uint32 k = 0; k != Length; k++) A[k * StrideA] += FVector3f(s); }
	inline void Mul(FVector3f* A, float s) { for (uint32 k = 0; k != Length; k++) A[k * StrideA] *= FVector3f(s); }
	inline void Div(FVector3f* A, float s) { for (uint32 k = 0; k != Length; k++) A[k * StrideA] /= FVector3f(s); }

	// zero(A)
	inline void Zero(FVector3f* A)
	{
		for (uint32 k = 0; k != Length; k++)
		{
			A[k * StrideA] = FVector3f::ZeroVector;
		}
	}

	// lerp(A, B, t)
	inline void Lerp(FVector3f* A, const FVector3f* B, float T)
	{
		for (uint32 k = 0; k != Length; k++)
		{
			A[k * StrideA] = FMath::Lerp(A[k * StrideA], B[k * StrideB], T);
		}
	}

	// dist(A, B) * dist(A, B)
	inline float DistSq(const FVector3f* A, const FVector3f* B)
	{
		float DD = 0.0f;
		{
			for (uint32 k = 0; k != Length; k++)
			{
				DD += FVector3f::DistSquared(A[k * StrideA], B[k * StrideB]);
			}
		}
		return DD;
	}

	// dist(A, B)
	inline float Dist(const FVector3f* A, const FVector3f* B)
	{
		float DD = DistSq(A, B);
		return FMath::Sqrt(DD);
	}
};

struct FIndexedStridedVectorSet
{
	TArray<FVector3f>& BaseA;
	TArray<FVector3f>& BaseB;
	uint32 IndexStrideA;
	uint32 IndexStrideB;
	FStridedVectorOps Ops;

	// i <op> j
	inline void Set(uint32 i, uint32 j) { Ops.Set(BaseA.GetData() + i * IndexStrideA, BaseB.GetData() + j * IndexStrideB); }
	inline void Add(uint32 i, uint32 j) { Ops.Add(BaseA.GetData() + i * IndexStrideA, BaseB.GetData() + j * IndexStrideB); }
	inline void Mul(uint32 i, uint32 j) { Ops.Mul(BaseA.GetData() + i * IndexStrideA, BaseB.GetData() + j * IndexStrideB); }
	inline void Div(uint32 i, uint32 j) { Ops.Div(BaseA.GetData() + i * IndexStrideA, BaseB.GetData() + j * IndexStrideB); }

	// i <op> scalar
	inline void Set(uint32 i, float s) { Ops.Set(BaseA.GetData() + i * IndexStrideA, s); }
	inline void Add(uint32 i, float s) { Ops.Add(BaseA.GetData() + i * IndexStrideA, s); }
	inline void Mul(uint32 i, float s) { Ops.Mul(BaseA.GetData() + i * IndexStrideA, s); }
	inline void Div(uint32 i, float s) { Ops.Div(BaseA.GetData() + i * IndexStrideA, s); }

	// zero(i)
	inline void Zero(uint32 i) { Ops.Zero(BaseA.GetData() + i * IndexStrideA); }

	// lerp(i, j, t)
	inline void Lerp(uint32 i, uint32 j, float t) { return Ops.Lerp(BaseA.GetData() + i * IndexStrideA, BaseB.GetData() + j * IndexStrideB, t); }

	// dist(i, j) * dist(i, j)
	inline float DistSq(uint32 i, uint32 j) { return Ops.DistSq(BaseA.GetData() + i * IndexStrideA, BaseB.GetData() + j * IndexStrideB); }

	// dist(i, j)
	inline float Dist(uint32 i, uint32 j) { return Ops.Dist(BaseA.GetData() + i * IndexStrideA, BaseB.GetData() + j * IndexStrideB); }
};

///////////////////////////////////////////////////////////////////////////////////////////////////
// curve clustering

class FClusterBuilder
{
public:
	uint32 GetEstNumLevels(float SplitRate, uint32 NumSamples)
	{
		return 1 + FMath::CeilToInt(FMath::LogX(SplitRate, NumSamples));
	}

	uint32 GetEstNumNodesAt(float SplitRate, uint32 LevelIndex)
	{
		return FMath::CeilToInt(FMath::Pow(SplitRate, LevelIndex));
	}

	uint32 GetEstNumNodesCumulative(float SplitRate, uint32 NumSamples)
	{
		return FMath::CeilToInt((FMath::Pow(SplitRate, GetEstNumLevels(SplitRate, NumSamples)) - 1.0f) / (SplitRate - 1.0f));
	}

	uint32 AllocateLevel(FClusterData& ClusterData)
	{
		uint32 AllocatedLevelIndex = ClusterData.NumLevels;

		ClusterData.NumLevels += 1;

		ClusterData.LevelClusterInd0.AddUninitialized(1);
		ClusterData.LevelClusterIndN.AddUninitialized(1);

		uint32 AllocatedLevelClusterMap0 = ClusterData.LevelClusterMap.Num();

		ClusterData.LevelClusterInd0[AllocatedLevelIndex] = AllocatedLevelClusterMap0;
		ClusterData.LevelClusterIndN[AllocatedLevelIndex] = AllocatedLevelClusterMap0;

		return AllocatedLevelIndex;
	}

	uint32 AllocateClusters(FClusterData& ClusterData, uint32 NumClustersAlloc)
	{
		uint32 AllocatedCluster0 = ClusterData.NumClusters;

		ClusterData.NumClusters += NumClustersAlloc;

		ClusterData.ClusterCentroid.AddUninitialized(NumClustersAlloc * ClusterData.NumCurveVertices);
		ClusterData.ClusterPopulation.AddUninitialized(NumClustersAlloc);
		ClusterData.ClusterRadius.AddUninitialized(NumClustersAlloc);
		ClusterData.ClusterLimits.AddUninitialized(NumClustersAlloc);
		ClusterData.ClusterVolume.AddUninitialized(NumClustersAlloc);
		ClusterData.ClusterPrimary.AddUninitialized(NumClustersAlloc);
		ClusterData.ClusterPrimaryW.AddUninitialized(NumClustersAlloc);

		ClusterData.ClusterDepth.AddUninitialized(NumClustersAlloc);
		ClusterData.ClusterParent.AddUninitialized(NumClustersAlloc);
		ClusterData.ClusterChild0.AddUninitialized(NumClustersAlloc);
		ClusterData.ClusterChildN.AddUninitialized(NumClustersAlloc);

		ClusterData.ClusterCurveInd0.AddUninitialized(NumClustersAlloc);
		ClusterData.ClusterCurveIndN.AddUninitialized(NumClustersAlloc);

		uint32 AllocatedLevelClusterMap0 = ClusterData.LevelClusterMap.Num();

		//NOTE: this map expansion has to be supplemented by first having added clusters from previous level that won't be split
		ClusterData.LevelClusterMap.AddUninitialized(NumClustersAlloc);
		ClusterData.LevelClusterIndN[ClusterData.NumLevels - 1] += NumClustersAlloc;
		
		for (uint32 AllocIdx = 0; AllocIdx != NumClustersAlloc; AllocIdx++)
		{
			ClusterData.LevelClusterMap[AllocatedLevelClusterMap0 + AllocIdx] = AllocatedCluster0 + AllocIdx;
		}

		return AllocatedCluster0;
	}

	uint32 AllocateCurveIndices(FClusterData& ClusterData, uint32 NumCurveIndicesAlloc)
	{
		uint32 AllocatedClusterCurveMap0 = ClusterData.ClusterCurveMap.Num();

		ClusterData.ClusterCurveMap.AddUninitialized(NumCurveIndicesAlloc);

		return AllocatedClusterCurveMap0;
	}

	struct FClusterBuildParams
	{
		uint32	MaxIterations;	// cluster max. iterations
		float	SplitRate;		// cluster split rate (must be above 1)
		uint32	SplitSeed;		// cluster split seed
		float	SnapRatio;		// centroid snap ratio (0 means no snap, 1 means snap to primary)
	};

	// builds cluster data
	FClusterData BuildClusterData(const FCurveData& CurveData, const FClusterBuildParams& BuildParams)
	{
		check(BuildParams.SplitRate > 1.0f);

		// early out when there are zero curves in input
		if (CurveData.NumCurves == 0 || CurveData.NumCurveVertices == 0 || BuildParams.SplitRate <= 1.0f)
		{
			return FClusterData
			{
				.NumCurves = 0,
				.NumCurveVertices = 0,
				.NumClusters = 0,
				.NumLevels = 0,
			};
		}

		// Hierarchical clustering, divisive approach.
		// 
		//           4				<---- level 0
		//       . ´   `.
		//      4        6			<---- level 1
		//    .´ `.    .´ `.
		//   1     4   6   8		<---- level 2
		//  / \   / \  |  / \
		// 0 1 2 3 4 5 6 7 8 9		<---- level 3
		//
		// Initialization:
		//	- first level has 1 cluster
		//	- first level centroid is sample average
		// 
		// Split strategy:
		//	- each level should have approximately 'SplitRate' times more clusters than the level prior
		//	- each cluster has split priority proportional to cluster radius
		//	- then for each level
		//		- compute num. desired clusters
		//		- compute num. splits from (num. desired clusters - num. clusters in previous level)
		//		- sort cluster indices by cluster split priority
		//		- distribute splits
		//		- execute splits
		//		- refine splits
		//	- clusters can survive multiple levels without being split
		//	- clusters each have one primary sample, which is most representative of the cluster
		//	- once a sample is primary, it is also guaranteed to be primary in all successive clusters
		//
		// Stop criteria:
		//	- finishes when all leaf clusters contain just a single curve

		uint32 EstNumLevels = GetEstNumLevels(BuildParams.SplitRate, CurveData.NumCurves);
		uint32 EstNumClusters = GetEstNumNodesCumulative(BuildParams.SplitRate, CurveData.NumCurves);
		uint32 EstNumCurveIndices = EstNumLevels * CurveData.NumCurves;

		// prepare cluster data
		FClusterData ClusterData;
		{
			ClusterData.NumCurves = CurveData.NumCurves;
			ClusterData.NumCurveVertices = CurveData.NumCurveVertices;

			ClusterData.NumClusters = 0;
			{
				ClusterData.ClusterCentroid.Reserve(EstNumClusters * CurveData.NumCurveVertices);

				ClusterData.ClusterPopulation.Reserve(EstNumClusters);	// built top-down (1)
				ClusterData.ClusterRadius.Reserve(EstNumClusters);		// built top-down (1)
				ClusterData.ClusterLimits.Reserve(EstNumClusters);		// built bottom-up (2) (DEFER)
				ClusterData.ClusterVolume.Reserve(EstNumClusters);		// built bottom-up (2) (DEFER)
				ClusterData.ClusterPrimary.Reserve(EstNumClusters);		// built top-down (1)
				ClusterData.ClusterPrimaryW.Reserve(EstNumClusters);	// built bottom-up (2) (DEFER)

				ClusterData.ClusterDepth.Reserve(EstNumClusters);		// built top-down (1)
				ClusterData.ClusterParent.Reserve(EstNumClusters);		// built top-down (1)
				ClusterData.ClusterChild0.Reserve(EstNumClusters);		// built top-down (1)
				ClusterData.ClusterChildN.Reserve(EstNumClusters);		// built top-down (1)

				ClusterData.ClusterCurveMap.Reserve(EstNumCurveIndices);// built top-down (1)
				ClusterData.ClusterCurveInd0.Reserve(EstNumClusters);	// built top-down (1)
				ClusterData.ClusterCurveIndN.Reserve(EstNumClusters);	// built top-down (1)
			}

			ClusterData.NumLevels = 0;
			{
				uint32 EstNumCurveRefs = EstNumLevels * CurveData.NumCurves;

				ClusterData.LevelClusterMap.Reserve(EstNumClusters);	// built top-down (1)
				ClusterData.LevelClusterInd0.Reserve(EstNumLevels);		// built top-down (1)
				ClusterData.LevelClusterIndN.Reserve(EstNumLevels);		// built top-down (1)
			}
		}

		// prepare cluster centroid ops
		FIndexedStridedVectorSet ClusterCentroidOps =
		{
			.BaseA = ClusterData.ClusterCentroid,
			.BaseB = const_cast<TArray<FVector3f>&>(CurveData.CurvePosition),
			.IndexStrideA = CurveData.NumCurveVertices,
			.IndexStrideB = CurveData.StrideCurve,
			.Ops = 
			{
				.Length = CurveData.NumCurveVertices,
				.StrideA = 1,
				.StrideB = CurveData.StrideCurveVertex,
			},
		};

		// prepare root level
		uint32 RootLevelIndex = AllocateLevel(ClusterData);
		{
			// allocate root cluster
			uint32 RootClusterIndex = AllocateClusters(ClusterData, 1);
			uint32 RootClusterCurveMap0 = AllocateCurveIndices(ClusterData, CurveData.NumCurves);

			// calc centroid
			{
				ClusterCentroidOps.Zero(RootClusterIndex);

				for (uint32 CurveIndex = 0; CurveIndex != CurveData.NumCurves; CurveIndex++)
				{
					ClusterCentroidOps.Add(RootClusterIndex, CurveIndex);
				}

				ClusterCentroidOps.Mul(RootClusterIndex, 1.0f / CurveData.NumCurves);
			}

			// calc centroid min-max
			float MinDistSq = FLT_MAX;
			float MaxDistSq = -FLT_MAX;
			uint32 MinDistCurve = -1;
			uint32 MaxDistCurve = -1;
			{
				for (uint32 CurveIndex = 0; CurveIndex != CurveData.NumCurves; CurveIndex++)
				{
					float DD = ClusterCentroidOps.DistSq(RootClusterIndex, CurveIndex);

					if (MinDistSq > DD)
					{
						MinDistSq = DD;
						MinDistCurve = CurveIndex;
					}

					if (MaxDistSq < DD)
					{
						MaxDistSq = DD;
						MaxDistCurve = CurveIndex;
					}
				}
			}

			// assign cluster
			ClusterData.ClusterPopulation[RootClusterIndex] = CurveData.NumCurves;
			ClusterData.ClusterPrimary[RootClusterIndex] = MinDistCurve;
			ClusterData.ClusterRadius[RootClusterIndex] = FMath::Sqrt(MaxDistSq);

			ClusterData.ClusterDepth[RootClusterIndex] = 0;
			ClusterData.ClusterParent[RootClusterIndex] = -1;
			ClusterData.ClusterChild0[RootClusterIndex] = 0;
			ClusterData.ClusterChildN[RootClusterIndex] = 0;

			// assign samples
			ClusterData.ClusterCurveInd0[RootClusterIndex] = 0;
			ClusterData.ClusterCurveIndN[RootClusterIndex] = CurveData.NumCurves;

			for (uint32 CurveIndex = 0; CurveIndex != CurveData.NumCurves; CurveIndex++)
			{
				ClusterData.ClusterCurveMap[CurveIndex] = CurveIndex;
			}

			// snap centroid to primary
			{
#if USE_PARTIAL_SNAP
				ClusterCentroidOps.Lerp(RootClusterIndex, MinDistCurve, BuildParams.SnapRatio);
#else
				ClusterCentroidOps.Set(RootClusterIndex, MinDistCurve);
#endif
			}
		}

		// split clusters one level at a time, until all clusters contain a single curve
		TArray<uint32> SplitParts;
		TArray<uint64> SplitQueue;
		TArray<uint64> SplitQueuePasses;
		TArray<uint64> SplitQueueCurves;

		TArray<uint32> BatchCurve;
		TArray<uint32> BatchCurveInv;
		TArray<uint32> BatchCurveOrigin;
		TArray<float> BatchCurveMinDistSq;
		TArray<float> BatchCurveMinDistPrefix;
		TArray<uint32> BatchCurveMinDistCluster;
		TArray<uint8> BatchCurveFlags;

		const uint8 BATCHCURVEFLAG_PRIMARY = 1u << 0;
		const uint8 BATCHCURVEFLAG_SELECTED = 1u << 1;
		{
			// allocate memory for the various buffers
			SplitParts.Reserve(CurveData.NumCurves);
			SplitQueue.Reserve(CurveData.NumCurves);
			SplitQueuePasses.Reserve(EstNumLevels);
			SplitQueueCurves.Reserve(CurveData.NumCurves);

			BatchCurve.Reserve(CurveData.NumCurves);
			BatchCurveInv.Reserve(CurveData.NumCurves);
			BatchCurveOrigin.Reserve(CurveData.NumCurves);
			BatchCurveMinDistSq.Reserve(CurveData.NumCurves);
			BatchCurveMinDistPrefix.Reserve(CurveData.NumCurves);
			BatchCurveMinDistCluster.Reserve(CurveData.NumCurves);
			BatchCurveFlags.Reserve(CurveData.NumCurves);
		}

		// split clusters, one level at a time, until all clusters contain a single curve
		while (true)
		{
			uint32 SplitLevelIndex = ClusterData.NumLevels - 1;
			uint32 SplitLevelClusterMap0 = ClusterData.LevelClusterInd0[SplitLevelIndex];
			uint32 SplitLevelClusterMapN = ClusterData.LevelClusterIndN[SplitLevelIndex];
			uint32 SplitLevelNumClusters = SplitLevelClusterMapN - SplitLevelClusterMap0;
			uint32 SplitLevelSeed = HashCombineFast(BuildParams.SplitSeed, GetTypeHash(SplitLevelIndex));

			check(SplitLevelNumClusters <= CurveData.NumCurves);

			// early out if finished
			if (SplitLevelNumClusters == CurveData.NumCurves)
			{
				//LOG("---- DONE at level %d ----", SplitLevelIndex);
				break;
			}

			// build split queue (candidates)
			{
				// cand desc:
				// 0x00000000FFFFFFFF = split index (level cluster index)
				// 0xFFFFFFFF00000000 = split priority (cluster radius)
				SplitQueue.Reset();

				//TODO consider parallelizing with InterlockedAdd for increments
				for (uint32 SplitIdx = 0; SplitIdx != SplitLevelNumClusters; SplitIdx++)
				{
					uint32 ClusterIndex = ClusterData.LevelClusterMap[SplitLevelClusterMap0 + SplitIdx];

					// insert cluster in queue if there are free samples in cluster
					if (ClusterData.ClusterPopulation[ClusterIndex] > 1)
					{
						uint32 SplitPri = BitCast<uint32>(ClusterData.ClusterRadius[ClusterIndex]);
						uint64 SplitKey = SplitIdx | (uint64)SplitPri << 32;

						SplitQueue.Push(SplitKey);
					}
				}

				SplitQueue.Sort();// sort ascending (highest priority last)
			}

			// process split queue (candidates) => split parts (from virtually executing splits)
			{
				SplitParts.Reset();
				SplitParts.AddZeroed(SplitLevelNumClusters);// zero-initialize since all candidates initially have zero split parts

				uint32 TargetNumClusters = FMath::Clamp(GetEstNumNodesAt(BuildParams.SplitRate, SplitLevelIndex + 1), 1u, CurveData.NumCurves);
				uint32 TargetNumClustersAdd = TargetNumClusters > SplitLevelNumClusters ? TargetNumClusters - SplitLevelNumClusters : 0;//TODO remove unless there are cases of overflow caught by check()

				check(TargetNumClusters > SplitLevelNumClusters);

				//LOG("SplitLevel %d, SplitLevelNumClusters %d, TargetNumClusters %d, TargetNumClustersAdd %d", SplitLevelIndex, SplitLevelNumClusters, TargetNumClusters, TargetNumClustersAdd);

				while (SplitQueue.Num() > 0 && (TargetNumClustersAdd-- > 0))
				{
					uint64 SplitKey = SplitQueue.Pop();// pop highest priority
					uint32 SplitIdx = SplitKey & 0xFFFFFFFFu;

					uint32 ClusterIndex = ClusterData.LevelClusterMap[SplitLevelClusterMap0 + SplitIdx];
					uint32 ClusterParts = 1 + (++SplitParts[SplitIdx]);// num. parts in cluster += 1

					// re-insert cluster in queue if there are still free samples in cluster
					if (ClusterParts < ClusterData.ClusterPopulation[ClusterIndex])
					{
						float ApproxPartsRadius = ClusterData.ClusterRadius[ClusterIndex] * FMath::InvSqrt((float)ClusterParts);// 2D
						//TODO evaluate
						//float ApproxPartsRadius = ClusterData.ClusterRadius[ClusterIndex] / ClusterParts;// 1D
						//float ApproxPartsRadius = ClusterData.ClusterRadius[ClusterIndex] / FMath::Pow((float)ClusterParts, 1.0f / (3.0f * ClusterData.NumCurveVertices));// nD

						uint32 ReSplitPri = BitCast<uint32>(ApproxPartsRadius);
						uint64 ReSplitKey = SplitIdx | (uint64)ReSplitPri << 32;

						int InsertAt = Algo::UpperBound(SplitQueue, ReSplitKey);// insert at first element > value
						if (InsertAt < SplitQueue.Num())
							SplitQueue.Insert(ReSplitKey, InsertAt);
						else
							SplitQueue.Push(ReSplitKey);
					}
				}
			}

			// allocate level
			uint32 WriteLevelIndex = AllocateLevel(ClusterData);

			// build work queue (also writes some early level data)
			{
				// split desc:
				// 0x00000000FFFFFFFF = cluster index
				// 0xFFFFFFFF00000000 = cluster parts
				SplitQueue.Reset(SplitLevelNumClusters);

				//TODO consider parallelizing with InterlockedAdd for increments
				for (uint32 SplitIdx = 0; SplitIdx != SplitLevelNumClusters; SplitIdx++)
				{
					uint32 ClusterIndex = ClusterData.LevelClusterMap[SplitLevelClusterMap0 + SplitIdx];
					uint32 ClusterParts = 1 + SplitParts[SplitIdx];

					if (ClusterParts > 1)
					{
						SplitQueue.Push(ClusterIndex | (uint64)ClusterParts << 32);
					}
					else
					{
						// copy indices of untouched clusters
						ClusterData.LevelClusterMap.Add(ClusterIndex);
						ClusterData.LevelClusterIndN[WriteLevelIndex]++;
					}
				}

#if 0
				SplitQueue.Sort([](uint64 A, uint64 B) { return A > B; });// sort descending (highest num. parts first)
#else
				SplitQueue.Sort([](uint64 A, uint64 B)
				{
					// negation of lower 32 bits ensures ascending cluster indices for equal num.parts
					uint64 An = (~A & 0xFFFFFFFFu) | (A & 0xFFFFFFFF00000000uLL);
					uint64 Bn = (~B & 0xFFFFFFFFu) | (B & 0xFFFFFFFF00000000uLL);
					return An > Bn;// sort descending (highest num. parts first)
				});
#endif
			}

			check(SplitQueue.Num() > 0);

			// NOTE:
			// at this point, we have a sorted and final work queue, and the order of work will not change going forward

			// pre-process work queue => split passes, split parts offsets, split queue curve offsets
			uint32 SplitQueueNumParts = 0;
			uint32 SplitQueueNumCurves = 0;
			{
				// re-use split parts array for per-item parts offset
				SplitParts.Reset();

				// curves desc:
				// 0x00000000FFFFFFFF = (indirect, batched) curve index 0 (first)
				// 0xFFFFFFFF00000000 = (indirect, batched) curve index N (after last)
				SplitQueueCurves.Reset();

				// pass desc:
				// 0x00000000FFFFFFFF = dispatch num. clusters
				// 0xFFFFFFFF00000000 = dispatch num. curves
				SplitQueuePasses.Reset();

				uint32 SplitPartsMaxPending = SplitQueue[0] >> 32;
				uint32 SplitPartsSum = 0;

				uint32 PassNumClustersAdd = 0;
				uint32 PassNumClusters = 0;
				uint32 PassNumCurves = 0;

				for (uint64 SplitItem : SplitQueue)
				{
					uint32 SplitClusterIndex = SplitItem & 0xFFFFFFFFu;
					uint32 SplitClusterParts = SplitItem >> 32;
					uint32 SplitClusterPopulation = ClusterData.ClusterPopulation[SplitClusterIndex];

					//TODO compute parts offsets separately to ensure increasing child cluster indices when enumerating parents (increasing)
					// per-item parts offset
					SplitParts.Push(SplitPartsSum);
					SplitPartsSum += SplitClusterParts;

					// per-item batched curve indices
					SplitQueueCurves.Push(PassNumCurves | ((uint64)PassNumCurves + (uint64)SplitClusterPopulation) << 32);

					// write out passes to reach num. splits required by smaller set before growing the set
					for (; SplitPartsMaxPending > SplitClusterParts; SplitPartsMaxPending--)
					{
						SplitQueuePasses.Push(PassNumClusters | (uint64)PassNumCurves << 32);
					}

					PassNumClusters += 1;
					PassNumCurves += SplitClusterPopulation;
				}

				// write out passes to reach num. splits required by full set
				for (; SplitPartsMaxPending > 0; SplitPartsMaxPending--)
				{
					SplitQueuePasses.Push(PassNumClusters | (uint64)PassNumCurves << 32);
				}

				// export totals
				SplitQueueNumParts = SplitPartsSum;
				SplitQueueNumCurves = PassNumCurves;

				//LOG("SplitQueue.Num() %d => SplitQueueNumParts %d + Transferred %d => POST TOTAL %d", SplitQueue.Num(), SplitQueueNumParts, ClusterData.LevelClusterIndN[WriteLevelIndex] - ClusterData.LevelClusterInd0[WriteLevelIndex], ClusterData.LevelClusterIndN[WriteLevelIndex] - ClusterData.LevelClusterInd0[WriteLevelIndex] + SplitQueueNumParts);
			}

			check(SplitQueuePasses.Num() >= 2);

			// store first added level cluster map index
			uint32 WriteLevelClusterMap0 = ClusterData.LevelClusterMap.Num();

			// allocate clusters
			uint32 WriteCluster0 = AllocateClusters(ClusterData, SplitQueueNumParts);
			uint32 WriteClusterN = WriteCluster0 + SplitQueueNumParts;

			// allocate curve indices
			uint32 WriteCurveMap0 = AllocateCurveIndices(ClusterData, SplitQueueNumCurves);
			uint32 WriteCurveMapN = WriteCurveMap0 + SplitQueueNumCurves;

			// process work queue => initialize cluster centroids
			{
				// execute first pass (selects primary)
				if (SplitQueuePasses.Num() > 0)
				{
					uint64 PassDesc = SplitQueuePasses.Pop();
					uint32 PassNumClusters = PassDesc & 0xFFFFFFFFu;
					uint32 PassNumCurves = PassDesc >> 32;

					BatchCurve.Reset();
					BatchCurve.AddUninitialized(PassNumCurves);

					BatchCurveInv.Reset();
					BatchCurveInv.AddUninitialized(CurveData.NumCurves);

					BatchCurveOrigin.Reset();
					BatchCurveOrigin.AddUninitialized(PassNumCurves);

					BatchCurveMinDistSq.Reset();
					BatchCurveMinDistSq.AddUninitialized(PassNumCurves);

					BatchCurveMinDistCluster.Reset();
					BatchCurveMinDistCluster.AddUninitialized(PassNumCurves);

					BatchCurveFlags.Reset();
					BatchCurveFlags.AddZeroed(PassNumCurves);// zero-initialize since all curves start out as non-primary, non-selected

					// [PARALLEL CLUSTERS]
					// initialize split cluster connectivity and first centroid
					PARALLEL_FOR_BEGIN(PassNumClusters, ThreadIdx)
					{
						uint64 SplitItem = SplitQueue[ThreadIdx];
						uint32 SplitClusterIndex = SplitItem & 0xFFFFFFFFu;
						uint32 SplitClusterParts = SplitItem >> 32;

						uint64 SplitItemCurves = SplitQueueCurves[ThreadIdx];
						uint32 SplitBatch0 = SplitItemCurves & 0xFFFFFFFFu;
						uint32 SplitBatchN = SplitItemCurves >> 32;

						// gather curve indices
						{
							uint32 CurveMapIndex = ClusterData.ClusterCurveInd0[SplitClusterIndex];

							for (uint32 BatchIndex = SplitBatch0; BatchIndex != SplitBatchN; BatchIndex++)
							{
								uint32 CurveIndex = ClusterData.ClusterCurveMap[CurveMapIndex++];

								BatchCurve[BatchIndex] = CurveIndex;
								BatchCurveInv[CurveIndex] = BatchIndex;
								BatchCurveOrigin[BatchIndex] = SplitClusterIndex;
							}
						}

						// connect nodes in tree
						const auto& SplitItemParts0 = SplitParts;// note that at this stage the array contains queue item split parts offsets (not counts)
						uint32 SplitClusterChild0 = WriteCluster0 + SplitItemParts0[ThreadIdx];
						{
							ClusterData.ClusterChild0[SplitClusterIndex] = SplitClusterChild0;
							ClusterData.ClusterChildN[SplitClusterIndex] = SplitClusterChild0;

							for (uint32 ChildIdx = 0; ChildIdx != SplitClusterParts; ChildIdx++)
							{
								ClusterData.ClusterDepth[SplitClusterChild0 + ChildIdx] = SplitLevelIndex + 1;
								ClusterData.ClusterParent[SplitClusterChild0 + ChildIdx] = SplitClusterIndex;
							}
						}

						// source first centroid directly from primary curve in split cluster
						uint32 SelectedCurveIndex = ClusterData.ClusterPrimary[SplitClusterIndex];
						uint32 SelectedChildIndex = ClusterData.ClusterChildN[SplitClusterIndex]++;
						{
							ClusterCentroidOps.Set(SelectedChildIndex, SelectedCurveIndex);
							ClusterData.ClusterPrimary[SelectedChildIndex] = SelectedCurveIndex;

							// mark curve selected and primary
							uint32 BatchIndex = BatchCurveInv[SelectedCurveIndex];
							{
								BatchCurveFlags[BatchIndex] |= BATCHCURVEFLAG_SELECTED;
								BatchCurveFlags[BatchIndex] |= BATCHCURVEFLAG_PRIMARY;
								BatchCurveMinDistSq[BatchIndex] = 0.0f;
								BatchCurveMinDistCluster[BatchIndex] = SelectedChildIndex;
							}
						}
					}
					PARALLEL_FOR_END

					// [PARALLEL CURVES]
					// initialize curve min. distance to centroids in split cluster (distance to first centroid)
					PARALLEL_FOR_BEGIN(PassNumCurves, ThreadIdx)
					{
						if ((BatchCurveFlags[ThreadIdx] & BATCHCURVEFLAG_SELECTED) == false)
						{
							uint32 CurveIndex = BatchCurve[ThreadIdx];
							uint32 SplitClusterIndex = BatchCurveOrigin[ThreadIdx];
							uint32 SplitClusterChild0 = ClusterData.ClusterChild0[SplitClusterIndex];

							float DD = ClusterCentroidOps.DistSq(SplitClusterChild0, CurveIndex);

							BatchCurveMinDistSq[ThreadIdx] = DD;
							BatchCurveMinDistCluster[ThreadIdx] = SplitClusterChild0;
						}
					}
					PARALLEL_FOR_END
				}

				// execute remaining passes
				while (SplitQueuePasses.Num() > 0)
				{
					uint64 PassDesc = SplitQueuePasses.Pop();
					uint32 PassNumClusters = PassDesc & 0xFFFFFFFFu;
					uint32 PassNumCurves = PassDesc >> 32;
					uint32 PassSeed = HashCombineFast(SplitLevelSeed, GetTypeHash(SplitQueuePasses.Num()));

					BatchCurveMinDistPrefix.Reset();
					BatchCurveMinDistPrefix.AddUninitialized(PassNumCurves);

					// [PARALLEL CLUSTERS]
					// select next centroid in split clusters
					PARALLEL_FOR_BEGIN(PassNumClusters, ThreadIdx)
					{
						uint64 SplitItem = SplitQueue[ThreadIdx];
						uint32 SplitClusterIndex = SplitItem & 0xFFFFFFFFu;

						uint64 SplitItemCurves = SplitQueueCurves[ThreadIdx];
						uint32 SplitBatch0 = SplitItemCurves & 0xFFFFFFFFu;
						uint32 SplitBatchN = SplitItemCurves >> 32;

						// update sum and prefix sum of curve min. distance to centroids in split cluster
						float BatchCurveMinDistSum = 0.0f;
						{
							for (uint32 BatchIndex = SplitBatch0; BatchIndex != SplitBatchN; BatchIndex++)
							{
								if (BatchCurveFlags[BatchIndex] & BATCHCURVEFLAG_SELECTED)
								{
									// previously selected curves do not contribute to prefix sum
									BatchCurveMinDistPrefix[BatchIndex] = BatchCurveMinDistSum;
								}
								else
								{
									// free curves always contribute to prefix sum (guaranteed minimal step)
									BatchCurveMinDistSum = FMath::Max(BatchCurveMinDistSum + BatchCurveMinDistSq[BatchIndex], nextafterf(BatchCurveMinDistSum, FLT_MAX));
									BatchCurveMinDistPrefix[BatchIndex] = BatchCurveMinDistSum;
								}
							}
						}

						// source next centroid from free curves in split cluster (pick curve with probability proportional to curve min. distance to centroids in split cluster)
						auto RngSeed = HashCombineFast(PassSeed, GetTypeHash(ThreadIdx));
						auto Rng = FRandomStream(RngSeed);

						// bias search value minimally towards 0 to ensure that upperbound always hits last contributing element
						auto SearchValue = nextafterf(Rng.GetFraction() * BatchCurveMinDistSum, 0.0f);
						auto SearchRange = MakeArrayView(BatchCurveMinDistPrefix.GetData() + SplitBatch0, SplitBatchN - SplitBatch0);
						auto SearchIndex = Algo::UpperBound(SearchRange, SearchValue) + SplitBatch0;

						// NOTE: upperbound binary search ensures that we pick an index where the value actually increases,
						// meaning that we skip past previously selected curves (since they do not increase the prefix sum).
						// in addition, free curves always contribute a non-zero value to avoid the all-values-zero case in
						// the event that all remaining curves would overlap exactly. finally, the value that we search for
						// is also biased minimally towards zero, to ensure that the upper bound condition holds also for
						// the last contributing element.

						uint32 SelectedCurveIndex = BatchCurve[SearchIndex];
						uint32 SelectedChildIndex = ClusterData.ClusterChildN[SplitClusterIndex]++;
						{
							ClusterCentroidOps.Set(SelectedChildIndex, SelectedCurveIndex);
							ClusterData.ClusterPrimary[SelectedChildIndex] = -1;

							// mark curve selected
							uint32 BatchIndex = SearchIndex;
							{
								BatchCurveFlags[BatchIndex] |= BATCHCURVEFLAG_SELECTED;
								BatchCurveMinDistSq[BatchIndex] = 0.0f;
								BatchCurveMinDistCluster[BatchIndex] = SelectedChildIndex;
							}

							//if (SplitClusterIndex == (SplitQueue[0] & 0xFFFFFFFFu))
							//{
							//	LOG("select: assign curve %d to new cluster -> %d", SelectedCurveIndex, SelectedChildIndex);
							//}
						}
					}
					PARALLEL_FOR_END

					// [PARALLEL CURVES]
					// update curve min. distance to centroids in split clusters (factor in distance to last added centroid)
					PARALLEL_FOR_BEGIN(PassNumCurves, ThreadIdx)
					{
						if ((BatchCurveFlags[ThreadIdx] & BATCHCURVEFLAG_SELECTED) == false)
						{
							uint32 CurveIndex = BatchCurve[ThreadIdx];
							uint32 SplitClusterIndex = BatchCurveOrigin[ThreadIdx];
							uint32 SplitClusterChildLast = ClusterData.ClusterChildN[SplitClusterIndex] - 1;

							float DD = ClusterCentroidOps.DistSq(SplitClusterChildLast, CurveIndex);

							if (BatchCurveMinDistSq[ThreadIdx] > DD)
							{
								BatchCurveMinDistSq[ThreadIdx] = DD;
								BatchCurveMinDistCluster[ThreadIdx] = SplitClusterChildLast;

								//if (SplitClusterIndex == (SplitQueue[0] & 0xFFFFFFFFu))
								//{
								//	LOG("split: assign curve %d (threadidx %d) to nearest cluster -> %d", CurveIndex, ThreadIdx, BatchCurveMinDistCluster[ThreadIdx]);
								//}
							}
						}
					}
					PARALLEL_FOR_END
				}
			}// end of process work queue

			// NOTE:
			// at this point, all cluster centroids have been initialized, and we are ready to refine the added clusters

			// refine clusters until 1) there are no more occuring changes, or 2) loop reached max. iterations
			for (uint32 RefineIteration = 0; RefineIteration != BuildParams.MaxIterations + 1; RefineIteration++)
			{
#if 1
				// reset cluster populations ahead of accumulation
				FMemory::Memzero(ClusterData.ClusterPopulation.GetData() + WriteCluster0, sizeof(uint32) * SplitQueueNumParts);
#else
				// [PARALLEL CLUSTERS]
				// reset cluster populations ahead of accumulation
				PARALLEL_FOR_BEGIN(SplitQueueNumParts, ThreadIdx)
				{
					ClusterData.ClusterPopulation[WriteCluster0 + ThreadIdx] = 0;
				}
				PARALLEL_FOR_END
#endif

				// [PARALLEL CURVES]
				// update cluster populations (scatter curves into clusters)
				PARALLEL_FOR_BEGIN(SplitQueueNumCurves, ThreadIdx)
				{
					FPlatformAtomics::InterlockedIncrement((int*)&ClusterData.ClusterPopulation[BatchCurveMinDistCluster[ThreadIdx]]);
				}
				PARALLEL_FOR_END

				// [PARALLEL CLUSTERS]
				// update cluster curve indices
				PARALLEL_FOR_BEGIN(SplitQueue.Num(), ThreadIdx)
				{
					uint64 SplitItem = SplitQueue[ThreadIdx];
					uint32 SplitClusterIndex = SplitItem & 0xFFFFFFFFu;
					uint32 SplitClusterChild0 = ClusterData.ClusterChild0[SplitClusterIndex];
					uint32 SplitClusterChildN = ClusterData.ClusterChildN[SplitClusterIndex];

					uint64 SplitItemCurves = SplitQueueCurves[ThreadIdx];
					uint32 SplitBatch0 = SplitItemCurves & 0xFFFFFFFFu;
					uint32 SplitBatchN = SplitItemCurves >> 32;

					// allocate bins
					{
						uint32 ChildBatch0 = SplitBatch0;

						for (uint32 ClusterIndex = SplitClusterChild0; ClusterIndex != SplitClusterChildN; ClusterIndex++)
						{
							ClusterData.ClusterCurveInd0[ClusterIndex] = WriteCurveMap0 + ChildBatch0;
							ClusterData.ClusterCurveIndN[ClusterIndex] = WriteCurveMap0 + ChildBatch0;
							ChildBatch0 += ClusterData.ClusterPopulation[ClusterIndex];
						}
					}

					// populate bins
					for (uint32 BatchIndex = SplitBatch0; BatchIndex != SplitBatchN; BatchIndex++)
					{
						uint32 ClusterIndex = BatchCurveMinDistCluster[BatchIndex];
						uint32 ClusterCurveMapIndex = ClusterData.ClusterCurveIndN[ClusterIndex]++;

						// add curve index to nearest cluster
						ClusterData.ClusterCurveMap[ClusterCurveMapIndex] = BatchCurve[BatchIndex];
					}
				}
				PARALLEL_FOR_END

				// [PARALLEL CLUSTERS]
				// update cluster centroids
				PARALLEL_FOR_BEGIN(SplitQueueNumParts, ThreadIdx)
				{
					uint32 ClusterIndex = WriteCluster0 + ThreadIdx;
					uint32 ClusterCurveMap0 = ClusterData.ClusterCurveInd0[ClusterIndex];
					uint32 ClusterCurveMapN = ClusterData.ClusterCurveIndN[ClusterIndex];
					uint32 ClusterPopulation = ClusterCurveMapN - ClusterCurveMap0;

					if (ClusterPopulation == 0)
					{
						// preserve centroids of abandoned clusters
						//TODO once implemented, reinitializion needs to happen before this point
					}
					else
					{
						ClusterCentroidOps.Zero(ClusterIndex);

						for (uint32 CurveMapIndex = ClusterCurveMap0; CurveMapIndex != ClusterCurveMapN; CurveMapIndex++)
						{
							ClusterCentroidOps.Add(ClusterIndex, ClusterData.ClusterCurveMap[CurveMapIndex]);
						}

						ClusterCentroidOps.Mul(ClusterIndex, 1.0f / ClusterPopulation);
					}

					// centroids of clusters with inherited primary curve are biased towards primary curve
					uint32 ClusterPrimary = ClusterData.ClusterPrimary[ClusterIndex];
					{
						if (ClusterPrimary != -1)
						{
#if USE_PARTIAL_SNAP
							// a snap ratio <1 means that a cluster with inherited primary will not as easily yield
							// its territory to another cluster (the primary might lie at the edge of the cluster
							// in its current iteration, for example, which would cause withdrawal in the next
							// iteration if centroid was fully snapped to the primary)
							ClusterCentroidOps.Lerp(ClusterIndex, ClusterPrimary, BuildParams.SnapRatio);
#else
							ClusterCentroidOps.Set(ClusterIndex, ClusterPrimary);
#endif
						}
					}
				}
				PARALLEL_FOR_END

				// (while still refining) re-assign curves to clusters after updating cluster centroids
				if (RefineIteration <= BuildParams.MaxIterations)
				{
					int ClustersChanged = 0;

					// [PARALLEL CURVES]
					// update curve min. distance to centroids in split clusters (assume all centroids changed)
					PARALLEL_FOR_BEGIN(SplitQueueNumCurves, ThreadIdx)
					{
						// primary curves contribute to clusters, but they are not reassigned
						if ((BatchCurveFlags[ThreadIdx] & BATCHCURVEFLAG_PRIMARY) == false)
						{
							uint32 CurveIndex = BatchCurve[ThreadIdx];

							uint32 SplitClusterIndex = BatchCurveOrigin[ThreadIdx];
							uint32 SplitClusterChild0 = ClusterData.ClusterChild0[SplitClusterIndex];
							uint32 SplitClusterChildN = ClusterData.ClusterChildN[SplitClusterIndex];

							// find nearest centroid in split cluster, beginning with existing selection
							float MinDistSq = FLT_MAX;// ClusterCentroidOps.DistSq(MinDistCluster, CurveIndex);
							uint32 MinDistCluster = -1;// BatchCurveMinDistCluster[ThreadIdx];

							for (uint32 ClusterIndex = SplitClusterChild0; ClusterIndex != SplitClusterChildN; ClusterIndex++)
							{
								float DD = ClusterCentroidOps.DistSq(ClusterIndex, CurveIndex);

								if (MinDistSq > DD)
								{
									MinDistSq = DD;
									MinDistCluster = ClusterIndex;
								}
							}

							// mark if assignment changed
							if (BatchCurveMinDistCluster[ThreadIdx] != MinDistCluster)
							{
								//if (SplitClusterIndex == (SplitQueue[0] & 0xFFFFFFFFu))
								//{
								//	LOG("refine[%d]: reassign curve %d from cluster %d -> %d  (mindist %f -> %f)", RefineIteration, CurveIndex, BatchCurveMinDistCluster[ThreadIdx], MinDistCluster, BatchCurveMinDistSq[ThreadIdx], MinDistSq);
								//}

								ClustersChanged = true;//TODO atomic or safe to ignore undef. behaviour?
							}

							// assign curve to nearest cluster
							BatchCurveMinDistSq[ThreadIdx] = MinDistSq;
							BatchCurveMinDistCluster[ThreadIdx] = MinDistCluster;
						}
					}
					PARALLEL_FOR_END

					// early out if were no changes to assigned clusters
					if (ClustersChanged == false)
					{
						break;
					}
				}
			}// end of refine clusters

			// prune empty clusters (this is often necessary, as one or more (but not all) centroids might have zero assigned samples)
			{
				uint32 ValidClusterN = WriteCluster0;
				uint32 ValidClusterTrim = 0;

				//LOG("added clusters %d", WriteClusterN - WriteCluster0);

				// compact cluster data
				for (uint32 AddedClusterIndex = WriteCluster0; AddedClusterIndex != WriteClusterN; AddedClusterIndex++)
				{
					uint32 SplitClusterIndex = ClusterData.ClusterParent[AddedClusterIndex];

					//LOG("added cluster #%d POPULATION %d", AddedClusterIndex - WriteCluster0, ClusterData.ClusterPopulation[AddedClusterIndex]);

					// patch child indices in parent cluster (shift down)
					if (ValidClusterTrim > 0)
					{
#if 0
						if (ClusterData.ClusterChild0[SplitClusterIndex] == AddedClusterIndex)
						{
							ClusterData.ClusterChild0[SplitClusterIndex] -= ValidClusterTrim;
							ClusterData.ClusterChildN[SplitClusterIndex] -= ValidClusterTrim;
						}
#else
						if (ClusterData.ClusterChild0[SplitClusterIndex] == AddedClusterIndex)
							ClusterData.ClusterChild0[SplitClusterIndex] = ValidClusterN;
						if (ClusterData.ClusterChildN[SplitClusterIndex] == AddedClusterIndex + 1)
							ClusterData.ClusterChildN[SplitClusterIndex] = ValidClusterN + 1;
#endif
					}

					// cluster is valid if not empty
					if (ClusterData.ClusterPopulation[AddedClusterIndex] != 0)
					{
						// compact if any prior cluster in same level is empty
						if (ValidClusterTrim > 0)
						{
							uint32 AddedCentroidVert0 = CurveData.NumCurveVertices * AddedClusterIndex;
							uint32 ValidCentroidVert0 = CurveData.NumCurveVertices * ValidClusterN;

							for (uint32 VertIdx = 0; VertIdx != CurveData.NumCurveVertices; VertIdx++)
							{
								ClusterData.ClusterCentroid[ValidCentroidVert0 + VertIdx] = ClusterData.ClusterCentroid[AddedCentroidVert0 + VertIdx];
							}

#define MOVE_CLUSTER_A(A) ClusterData.A[ValidClusterN] = ClusterData.A[AddedClusterIndex];
							MOVE_CLUSTER_A(ClusterPopulation)
							MOVE_CLUSTER_A(ClusterRadius)
							MOVE_CLUSTER_A(ClusterLimits)
							MOVE_CLUSTER_A(ClusterVolume)
							MOVE_CLUSTER_A(ClusterPrimary)
							MOVE_CLUSTER_A(ClusterPrimaryW)
							MOVE_CLUSTER_A(ClusterDepth)
							MOVE_CLUSTER_A(ClusterParent)
							MOVE_CLUSTER_A(ClusterChild0)
							MOVE_CLUSTER_A(ClusterChildN)
							MOVE_CLUSTER_A(ClusterCurveInd0)
							MOVE_CLUSTER_A(ClusterCurveIndN)
#undef MOVE_CLUSTER_A

							// patch cluster indices in level cluster map (just rewrite them)
							uint32 ValidIdx = ValidClusterN - WriteCluster0;
							{
								ClusterData.LevelClusterMap[WriteLevelClusterMap0 + ValidIdx] = ValidClusterN;
							}
						}

						// count valid
						ValidClusterN++;
					}
					else
					{
						//// patch child indices in parent cluster (decrement num. children)
						//ClusterData.ClusterChildN[SplitClusterIndex]--;

						// count empty
						ValidClusterTrim++;
					}
				}

				// trim cluster data
				if (ValidClusterTrim > 0)
				{
					ClusterData.NumClusters -= ValidClusterTrim;
					ClusterData.ClusterCentroid.SetNum(ClusterData.ClusterCentroid.Num() - ValidClusterTrim * CurveData.NumCurveVertices, EAllowShrinking::No);

#define TRIM_CLUSTER_A(A) ClusterData.A.SetNum(ClusterData.A.Num() - ValidClusterTrim, EAllowShrinking::No);
					TRIM_CLUSTER_A(ClusterPopulation)
					TRIM_CLUSTER_A(ClusterRadius)
					TRIM_CLUSTER_A(ClusterLimits)
					TRIM_CLUSTER_A(ClusterVolume)
					TRIM_CLUSTER_A(ClusterPrimary)
					TRIM_CLUSTER_A(ClusterPrimaryW)
					TRIM_CLUSTER_A(ClusterDepth)
					TRIM_CLUSTER_A(ClusterParent)
					TRIM_CLUSTER_A(ClusterChild0)
					TRIM_CLUSTER_A(ClusterChildN)
					TRIM_CLUSTER_A(ClusterCurveInd0)
					TRIM_CLUSTER_A(ClusterCurveIndN)
#undef TRIM_CLUSTER_A

					ClusterData.LevelClusterMap.SetNum(ClusterData.LevelClusterMap.Num() - ValidClusterTrim, EAllowShrinking::No);
					ClusterData.LevelClusterIndN[WriteLevelIndex] -= ValidClusterTrim;

					SplitQueueNumParts -= ValidClusterTrim;
				}

				//LOG("**** Num Clusters After Pruning: %d", ClusterData.LevelClusterIndN[WriteLevelIndex] - ClusterData.LevelClusterInd0[WriteLevelIndex]);
			}

			// NOTE:
			// at this point, all added clusters in current level have been refined and are ready to be finalized

			// [PARALLEL CLUSTERS]
			// resolve cluster primary (nearest sample to centroid) and cluster radius (farthest sample distance)
			PARALLEL_FOR_BEGIN(SplitQueueNumParts, ThreadIdx)
			{
				uint32 ClusterIndex = WriteCluster0 + ThreadIdx;
				uint32 ClusterCurveMap0 = ClusterData.ClusterCurveInd0[ClusterIndex];
				uint32 ClusterCurveMapN = ClusterData.ClusterCurveIndN[ClusterIndex];

				float MaxDistSq = -FLT_MAX;
				float MinDistSq = FLT_MAX;
				uint32 MinDistCurve = -1;

				for (uint32 CurveMapIndex = ClusterCurveMap0; CurveMapIndex != ClusterCurveMapN; CurveMapIndex++)
				{
					uint32 CurveIndex = ClusterData.ClusterCurveMap[CurveMapIndex];
					uint32 CurveBatchIndex = BatchCurveInv[CurveIndex];

					float DD = BatchCurveMinDistSq[CurveBatchIndex];

					if (MaxDistSq < DD)
						MaxDistSq = DD;

					if (MinDistSq > DD)
					{
						MinDistSq = DD;
						MinDistCurve = CurveIndex;
					}

					// existing primary takes priority
					if (BatchCurveFlags[CurveBatchIndex] & BATCHCURVEFLAG_PRIMARY)
					{
						MinDistSq = 0.0f;
						MinDistCurve = CurveIndex;
					}
				}

				// snap centroid to primary
				{
#if USE_PARTIAL_SNAP
					ClusterCentroidOps.Lerp(ClusterIndex, MinDistCurve, BuildParams.SnapRatio);
#else
					ClusterCentroidOps.Set(ClusterIndex, MinDistCurve);
#endif
				}

				ClusterData.ClusterPrimary[ClusterIndex] = MinDistCurve;
				ClusterData.ClusterRadius[ClusterIndex] = FMath::Sqrt(MaxDistSq);
			}
			PARALLEL_FOR_END
		}// end of split clusters one level at a time

		// NOTE:
		// at this point, the cluster tree is mostly complete, pending only inclusive attributes
		// that are best computed bottom-up (cluster curve limits and cluster curve volume), and
		// derived attributes (primary curve volume multiplier to match cluster curve volume)

		// resolve cluster curve limits, cluster curve volume
		{
			// initialization in leaf clusters
			uint32 LeafLevelIndex = ClusterData.NumLevels - 1;
			{
				uint32 LevelClusterMap0 = ClusterData.LevelClusterInd0[LeafLevelIndex];//TODO source first ADDED cluster
				uint32 LevelClusterMapN = ClusterData.LevelClusterIndN[LeafLevelIndex];
				uint32 LevelClusterPopulation = LevelClusterMapN - LevelClusterMap0;

				PARALLEL_FOR_BEGIN(LevelClusterPopulation, ThreadIdx)
				{
					uint32 ClusterIndex = ClusterData.LevelClusterMap[LevelClusterMap0 + ThreadIdx];

					auto& WriteClusterLimits = ClusterData.ClusterLimits[ClusterIndex];
					auto& WriteClusterVolume = ClusterData.ClusterVolume[ClusterIndex];
					{
						WriteClusterLimits.LengthMin = FLT_MAX;
						WriteClusterLimits.LengthMax = -FLT_MAX;
						WriteClusterLimits.RadiusMin = FLT_MAX;
						WriteClusterLimits.RadiusMax = -FLT_MAX;
						WriteClusterVolume = 0.0f;
					}

					uint32 ClusterCurveMap0 = ClusterData.ClusterCurveInd0[ClusterIndex];
					uint32 ClusterCurveMapN = ClusterData.ClusterCurveIndN[ClusterIndex];

					for (uint32 CurveMapIndex = ClusterCurveMap0; CurveMapIndex != ClusterCurveMapN; CurveMapIndex++)
					{
						uint32 CurveIndex = ClusterData.ClusterCurveMap[CurveMapIndex];

						float CurveLength = CurveData.CurveLength[CurveIndex];
						float CurveRadius = CurveData.CurveRadius[CurveIndex];
						float CurveVolume = CurveLength * CurveRadius * CurveRadius * PI;

						WriteClusterLimits.LengthMin = FMath::Min(WriteClusterLimits.LengthMin, CurveLength);
						WriteClusterLimits.LengthMax = FMath::Max(WriteClusterLimits.LengthMax, CurveLength);
						WriteClusterLimits.RadiusMin = FMath::Min(WriteClusterLimits.RadiusMin, CurveRadius);
						WriteClusterLimits.RadiusMax = FMath::Max(WriteClusterLimits.RadiusMax, CurveRadius);
						WriteClusterVolume += CurveVolume;
					}

					uint32 ClusterPrimary = ClusterData.ClusterPrimary[ClusterIndex];
					{
						float PrimaryLength = CurveData.CurveLength[ClusterPrimary];
						float PrimaryRadius = CurveData.CurveRadius[ClusterPrimary];
						float PrimaryVolume = PrimaryLength * PrimaryRadius * PrimaryRadius * PI;

						ClusterData.ClusterPrimaryW[ClusterIndex] = WriteClusterVolume / PrimaryVolume;
					}

					// late initialization (termination) of leaf cluster child indices
					ClusterData.ClusterChild0[ClusterIndex] = ClusterIndex;
					ClusterData.ClusterChildN[ClusterIndex] = ClusterIndex;
				}
				PARALLEL_FOR_END
			}

			// bottom-up resolve in non-leaf clusters
			for (int LevelIndex = LeafLevelIndex - 1; LevelIndex >= 0; LevelIndex--)
			{
				uint32 LevelClusterMap0 = ClusterData.LevelClusterInd0[LevelIndex];//TODO source first ADDED cluster
				uint32 LevelClusterMapN = ClusterData.LevelClusterIndN[LevelIndex];
				uint32 LevelClusterPopulation = LevelClusterMapN - LevelClusterMap0;

				PARALLEL_FOR_BEGIN(LevelClusterPopulation, ThreadIdx)
				{
					uint32 ClusterIndex = ClusterData.LevelClusterMap[LevelClusterMap0 + ThreadIdx];

					auto& WriteClusterLimits = ClusterData.ClusterLimits[ClusterIndex];
					auto& WriteClusterVolume = ClusterData.ClusterVolume[ClusterIndex];
					{
						WriteClusterLimits.LengthMin = FLT_MAX;
						WriteClusterLimits.LengthMax = -FLT_MAX;
						WriteClusterLimits.RadiusMin = FLT_MAX;
						WriteClusterLimits.RadiusMax = -FLT_MAX;
						WriteClusterVolume = 0.0f;
					}

					uint32 ClusterChild0 = ClusterData.ClusterChild0[ClusterIndex];
					uint32 ClusterChildN = ClusterData.ClusterChildN[ClusterIndex];

					for (uint32 ClusterChildIndex = ClusterChild0; ClusterChildIndex != ClusterChildN; ClusterChildIndex++)
					{
						const auto& ReadClusterLimits = ClusterData.ClusterLimits[ClusterChildIndex];
						const auto& ReadClusterVolume = ClusterData.ClusterVolume[ClusterChildIndex];

						WriteClusterLimits.LengthMin = FMath::Min(WriteClusterLimits.LengthMin, ReadClusterLimits.LengthMin);
						WriteClusterLimits.LengthMax = FMath::Max(WriteClusterLimits.LengthMax, ReadClusterLimits.LengthMax);
						WriteClusterLimits.RadiusMin = FMath::Min(WriteClusterLimits.RadiusMin, ReadClusterLimits.RadiusMin);
						WriteClusterLimits.RadiusMax = FMath::Max(WriteClusterLimits.RadiusMax, ReadClusterLimits.RadiusMax);
						WriteClusterVolume += ReadClusterVolume;
					}

					uint32 ClusterPrimary = ClusterData.ClusterPrimary[ClusterIndex];
					{
						float PrimaryLength = CurveData.CurveLength[ClusterPrimary];
						float PrimaryRadius = CurveData.CurveRadius[ClusterPrimary];
						float PrimaryVolume = PrimaryLength * PrimaryRadius * PrimaryRadius * PI;

						ClusterData.ClusterPrimaryW[ClusterIndex] = WriteClusterVolume / PrimaryVolume;
					}
				}
				PARALLEL_FOR_END
			}
		}// end of resolve cluster limits, cluster volume

		// and we're done
		return ClusterData;
	}// end of BuildClusterData

	// builds additional cluster data (per-level lookup tables)
	FClusterDataEx BuildClusterDataEx(const FClusterData& ClusterData)
	{
		uint32 NumEntriesPerLevel = ClusterData.NumCurves;
		uint32 NumEntriesAllLevels = ClusterData.NumLevels * NumEntriesPerLevel;

		// prepare additional cluster data
		FClusterDataEx ClusterDataEx;
		{
			ClusterDataEx.NumCurves = ClusterData.NumCurves;
			ClusterDataEx.NumLevels = ClusterData.NumLevels;
			{
				ClusterDataEx.LevelCurveCluster.AddUninitialized(NumEntriesAllLevels);
				ClusterDataEx.LevelCurvePrimary.AddUninitialized(NumEntriesAllLevels);
				ClusterDataEx.LevelCurveVolumeW.AddUninitialized(NumEntriesAllLevels);
			}
		}

		// build per-level lookup tables
		for (uint32 LevelIndex = 0; LevelIndex != ClusterData.NumLevels; LevelIndex++)
		{
			auto LevelCurveCluster = ClusterDataEx.LevelCurveCluster.GetData() + (LevelIndex * NumEntriesPerLevel);
			auto LevelCurvePrimary = ClusterDataEx.LevelCurvePrimary.GetData() + (LevelIndex * NumEntriesPerLevel);
			auto LevelCurveVolumeW = ClusterDataEx.LevelCurveVolumeW.GetData() + (LevelIndex * NumEntriesPerLevel);

			uint32 LevelClusterMap0 = ClusterData.LevelClusterInd0[LevelIndex];
			uint32 LevelClusterMapN = ClusterData.LevelClusterIndN[LevelIndex];
			uint32 LevelNumClusters = LevelClusterMapN - LevelClusterMap0;

			PARALLEL_FOR_BEGIN(LevelNumClusters, ThreadIdx)
			{
				uint32 ClusterIndex = ClusterData.LevelClusterMap[LevelClusterMap0 + ThreadIdx];
				uint32 ClusterPrimary = ClusterData.ClusterPrimary[ClusterIndex];
				uint32 ClusterDepthMin = ClusterData.ClusterDepth[ClusterIndex];
				uint32 ClusterDepthMax = ClusterDepthMin;
				{
					uint32 ClusterChild0 = ClusterData.ClusterChild0[ClusterIndex];
					uint32 ClusterChildN = ClusterData.ClusterChildN[ClusterIndex];

					if (ClusterChild0 != ClusterChildN)
					{
						ClusterDepthMax = ClusterData.ClusterDepth[ClusterChild0] - 1;
					}
				}

				uint32 ClusterCurveMap0 = ClusterData.ClusterCurveInd0[ClusterIndex];
				uint32 ClusterCurveMapN = ClusterData.ClusterCurveIndN[ClusterIndex];

				for (uint32 CurveMapIndex = ClusterCurveMap0; CurveMapIndex != ClusterCurveMapN; CurveMapIndex++)
				{
					uint32 CurveIndex = ClusterData.ClusterCurveMap[CurveMapIndex];

					LevelCurveCluster[CurveIndex] = ClusterIndex;
					LevelCurvePrimary[CurveIndex] = ClusterPrimary;

					if (ClusterPrimary == CurveIndex)
					{
						// primary curve carries volume of cluster
						LevelCurveVolumeW[CurveIndex] = ClusterData.ClusterPrimaryW[ClusterIndex];
					}
					else
					{
#if 1
						// non-primary curve carries nothing
						LevelCurveVolumeW[CurveIndex] = 0.0f;
#else
						if (ClusterDepthMax > ClusterDepthMin)
						{
							// non-primary curve in cluster spanning multiple levels
							LevelCurveVolumeW[CurveIndex] = (LevelIndex - ClusterDepthMin) / (float)(ClusterDepthMax - ClusterDepthMin + 1);
						}
						else
						{
							// non-primary curve in cluster spanning single level
							LevelCurveVolumeW[CurveIndex] = 0.0f;
						}
#endif
					}
				}
			}
			PARALLEL_FOR_END
		}// end of build per-level lookup tables

		// done
		return ClusterDataEx;
	}// end of BuildClusterDataEx
};// end of FClusterBuilder
