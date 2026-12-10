// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "CurveSkinningDefinitions.h"

// Curve Skinning data
struct FCurveSkinningData
{
	FVector3f& GetPoint(uint32 CurveIt, uint32 PointIt)				{ return Points[CurveIt * NumPointsPerCurve + PointIt]; }
	const FVector3f& GetPoint(uint32 CurveIt, uint32 PointIt) const	{ return Points[CurveIt * NumPointsPerCurve + PointIt]; }
	uint32 GetNumCurves() const										{ return NumPointsPerCurve > 0 ? Points.Num() / NumPointsPerCurve : 0u; }
	uint32 GetNumPointsPerCurve() const								{ return NumPointsPerCurve; }
	bool IsValid() const 											{ return NumPointsPerCurve > 0 && Points.Num() > 0; }

	TArray<FVector3f> Points;
	uint32 NumPointsPerCurve = 0;

	friend FArchive& operator<<(FArchive& Ar, FCurveSkinningData& D)
	{
		Ar << D.Points;
		Ar << D.NumPointsPerCurve;
		return Ar;
	}
};

// Returns the FGuid identifying the built-in global curve simulation provider.
ENGINE_API const FGuid& GetCurveSimulationProviderId();

// Per-primitive render-thread proxy
//
// Constructed by the owning FPrimitiveSceneProxy (e.g. Nanite::FGroomSceneProxy) inside
// CreateRenderThreadResources() and pushed into the renderer's curve-skinning extension
// via ICurveSkinningSceneExtension::Register() — the extension takes ownership
// of the proxy from that point until DestroyRenderThreadResources() unregisters it.
class FCurveSkinningSceneExtensionProxy
{
public:
	ENGINE_API FCurveSkinningSceneExtensionProxy(
		const FCurveSkinningData& InData,
		const void* InRestDataKey,
		const FGuid& InProviderId);

	virtual ~FCurveSkinningSceneExtensionProxy() = default;

	uint32 GetNumCurves() const 					{ return NumCurves; }
	uint32 GetNumPointsPerCurve()const				{ return NumPointsPerCurve; }
	uint32 GetTotalPointCount() const				{ return NumCurves * NumPointsPerCurve; }
	uint32 GetRestFloatCount() const 				{ return GetTotalPointCount() * CURVESKINNING_FLOATS_PER_POINT; }
	const void* GetRestDataKey() const 				{ return RestDataKey; }
	const FGuid& GetDataProviderId() const			{ return ProviderId; }
	TConstArrayView<float> GetRestPositions() const { return RestPositions; }

private:
	uint32 NumCurves = 0;
	uint32 NumPointsPerCurve = 0;
	FGuid ProviderId;
	const void* RestDataKey = nullptr;
	// Non-owning view into FCurveSkinningData::Points reinterpreted as float[].
	// FCurveSkinningData must outlive this proxy (it lives on FGroomAssetRenderData).
	TConstArrayView<float> RestPositions;

	friend class FCurveSkinningSceneExtension;
};
