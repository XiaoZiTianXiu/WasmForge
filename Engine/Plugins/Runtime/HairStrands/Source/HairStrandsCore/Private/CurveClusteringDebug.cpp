// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CurveClusteringDebug.h"
#include "CurveClustering.h"

#include "SceneViewExtension.h"
#include "Misc/CoreDelegates.h"

#include "DrawDebugHelpers.h"

///////////////////////////////////////////////////////////////////////////////////////////////////
// CVars

static TAutoConsoleVariable<bool> CVarCurveClusteringDebug(
	TEXT("r.CurveClustering.Debug"),
	false,
	TEXT("Enable curve clustering debug visualization."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarCurveClusteringDebugLOD(
	TEXT("r.CurveClustering.DebugLOD"),
	3,
	TEXT("Curve clustering debug LOD."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarCurveClusteringDebugCurves_ScatterNum(
	TEXT("r.CurveClustering.DebugCurves.Num"),
	10000,
	TEXT("Curve clustering debug curves scatter num."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarCurveClusteringDebugCurves_ScatterSeed(
	TEXT("r.CurveClustering.DebugCurves.Seed"),
	12345,
	TEXT("Curve clustering debug curves scatter seed."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarCurveClusteringDebugConfig_MaxIterations(
	TEXT("r.CurveClustering.DebugConfig.MaxIterations"),
	0,
	TEXT("Curve clustering debug config max iterations."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarCurveClusteringDebugConfig_SplitRate(
	TEXT("r.CurveClustering.DebugConfig.SplitRate"),
	2.0f,
	TEXT("Curve clustering debug config split rate."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<int32> CVarCurveClusteringDebugConfig_SplitSeed(
	TEXT("r.CurveClustering.DebugConfig.SplitSeed"),
	12345,
	TEXT("Curve clustering debug config split seed."),
	ECVF_RenderThreadSafe
);

static TAutoConsoleVariable<float> CVarCurveClusteringDebugConfig_SnapRatio(
	TEXT("r.CurveClustering.DebugConfig.SnapRatio"),
	0.5f,
	TEXT("Curve clustering debug config snap ratio."),
	ECVF_RenderThreadSafe
);

///////////////////////////////////////////////////////////////////////////////////////////////////
// Curve clustering debug view

void CurveClusteringDebugView(const FSceneViewFamily& ViewFamily)
{
	auto Scene = ViewFamily.Scene;
	if (Scene == nullptr)
		return;

	auto World = Scene->GetWorld();
	if (World == nullptr)
		return;

	// generate curves
	FCurveData CurveData;
	{
		CurveData.NumCurves = CVarCurveClusteringDebugCurves_ScatterNum.GetValueOnAnyThread();
		CurveData.NumCurveVertices = 1;

		CurveData.StrideCurve = CurveData.NumCurveVertices;
		CurveData.StrideCurveVertex = 1;
	
		FRandomStream Rng(CVarCurveClusteringDebugCurves_ScatterSeed.GetValueOnAnyThread());

		//double T = 0.1f * World->GetRealTimeSeconds();

		for (uint32 i = 0; i != CurveData.NumCurves; i++)
		{
			for (uint32 j = 0; j != CurveData.NumCurveVertices; j++)
			{
				FVector3f CurveVertex(
					Rng.FRandRange(0, 100),// + 20.0f * FMath::Sin(T + Rng.GetFraction() * 2.0f * PI),
					Rng.FRandRange(0, 100),
					j
				);
				CurveData.CurvePosition.Push(CurveVertex);
			}

			CurveData.CurveLength.Push(1.0f);
			CurveData.CurveRadius.Push(1.0f);
		}
	}

	// build clusters
	FClusterBuilder::FClusterBuildParams BuildConf;
	{
		BuildConf.MaxIterations = FMath::Max(0, CVarCurveClusteringDebugConfig_MaxIterations.GetValueOnAnyThread());
		BuildConf.SplitRate = FMath::Max(2.0f, CVarCurveClusteringDebugConfig_SplitRate.GetValueOnAnyThread());
		BuildConf.SplitSeed = CVarCurveClusteringDebugConfig_SplitSeed.GetValueOnAnyThread();
		BuildConf.SnapRatio = CVarCurveClusteringDebugConfig_SnapRatio.GetValueOnAnyThread();
	}

	BuildConf.MaxIterations = (GFrameCounter / 10) % (BuildConf.MaxIterations + 1);

	// build clusters
	FClusterBuilder ClusterBuilder;
	FClusterData ClusterData = ClusterBuilder.BuildClusterData(CurveData, BuildConf);

	// draw clusters
	if (ClusterData.NumLevels > 0)
	{
		const float LifeTime = -1.0f;
		const float Thickness = 0.1f;

		uint32 LevelIndex = 0;
		{
			int DebugLOD = CVarCurveClusteringDebugLOD.GetValueOnAnyThread();
			if (DebugLOD == -1)
				LevelIndex = (GFrameCounter / 10) % ClusterData.NumLevels;
			else
				LevelIndex = (uint32)FMath::Clamp(DebugLOD, 0, ClusterData.NumLevels - 1);
		}

		uint32 LevelClusterMap0 = ClusterData.LevelClusterInd0[LevelIndex];
		uint32 LevelClusterMapN = ClusterData.LevelClusterIndN[LevelIndex];
		uint32 LevelClusterCount = LevelClusterMapN - LevelClusterMap0;

		for (uint32 ClusterMapIndex = LevelClusterMap0; ClusterMapIndex != LevelClusterMapN; ClusterMapIndex++)
		{
			uint32 ClusterIndex = ClusterData.LevelClusterMap[ClusterMapIndex];
			uint32 ClusterPrimary = ClusterData.ClusterPrimary[ClusterIndex];
			uint32 ClusterPopulation = ClusterData.ClusterPopulation[ClusterIndex];
			float ClusterRadius = ClusterData.ClusterRadius[ClusterIndex];

			if (ClusterPrimary == -1)
				continue;

#if 0
			FColor Color = FColor::MakeRedToGreenColorFromScalar(1.0f - ClusterPrimary / (float)ClusterData.NumCurves);
#else
			FColor Color = FColor::MakeRedToGreenColorFromScalar(1.0f - (ClusterIndex - LevelClusterMap0) / (float)FMath::Max(1u, LevelClusterCount - 1));
#endif
			FVector P = (FVector)CurveData.CurvePosition[ClusterPrimary * CurveData.StrideCurve];
			FVector X = (FVector)ClusterData.ClusterCentroid[ClusterIndex * CurveData.NumCurveVertices];

			if (ClusterPopulation == 0)
				continue;

			DrawDebugPoint(World, P, 2.0f, Color, false, LifeTime, 0);

			if (ClusterPopulation == 1)
				continue;

			DrawDebugCircle(World, FRotationTranslationMatrix(FRotator(90, 0, 0), X), ClusterRadius, 32, Color, false, LifeTime, 0, Thickness, false);

			uint32 ClusterCurveMap0 = ClusterData.ClusterCurveInd0[ClusterIndex];
			uint32 ClusterCurveMapN = ClusterData.ClusterCurveIndN[ClusterIndex];

			for (uint32 CurveMapIndex = ClusterCurveMap0; CurveMapIndex != ClusterCurveMapN; CurveMapIndex++)
			{
				uint32 CurveIndex = ClusterData.ClusterCurveMap[CurveMapIndex];

				FVector Q = (FVector)CurveData.CurvePosition[CurveIndex * CurveData.StrideCurve];

				DrawDebugLine(World, P, Q, Color, false, LifeTime, 0, Thickness);
			}
		}
	}
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Curve clustering debug view, scene view extension

class FCurveClusteringDebugSceneViewExtension : public FSceneViewExtensionBase
{
public:
	FCurveClusteringDebugSceneViewExtension(const FAutoRegister& AutoRegister) : FSceneViewExtensionBase(AutoRegister)
	{
	}

	virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override
	{
		return CVarCurveClusteringDebug.GetValueOnAnyThread();
	}

	virtual void SetupViewFamily(FSceneViewFamily& ViewFamily) override
	{
		CurveClusteringDebugView(ViewFamily);
	}
};

///////////////////////////////////////////////////////////////////////////////////////////////////
// Curve clustering debug view, registration

namespace
{
	TSharedPtr<FCurveClusteringDebugSceneViewExtension, ESPMode::ThreadSafe> GSceneViewExtension;
	FDelegateHandle PostEngineInitHandle;
}

void CurveClusteringDebugViewRegistration()
{
	if (GEngine)
	{
		GSceneViewExtension = FSceneViewExtensions::NewExtension<FCurveClusteringDebugSceneViewExtension>();
	}
	else
	{
		PostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddStatic(&CurveClusteringDebugViewRegistration);
	}
}

void CurveClusteringDebugViewShutdown()
{
	FCoreDelegates::GetOnPostEngineInit().Remove(PostEngineInitHandle);
	GSceneViewExtension.Reset();
}
