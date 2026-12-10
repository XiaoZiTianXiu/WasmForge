// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CurveSkinningSceneExtensionProxy.h"
#include "CurveSkinningDefinitions.h"

// The GUID identifying the built-in global curve simulation provider.
// Must match CurveSimulationProvider.cpp in the Renderer module.
static const FGuid GCurveSimulationProviderId(0x9C4D23E5, 0x6A7F8B91, 0xB2C3D4E5, 0xF6071829);

const FGuid& GetCurveSimulationProviderId()
{
	return GCurveSimulationProviderId;
}

FCurveSkinningSceneExtensionProxy::FCurveSkinningSceneExtensionProxy(
	const FCurveSkinningData& InData,
	const void* InRestDataKey,
	const FGuid& InProviderId)
	: NumCurves(InData.GetNumCurves())
	, NumPointsPerCurve(InData.GetNumPointsPerCurve())
	, ProviderId(InProviderId)
	, RestDataKey(InRestDataKey)
{
	// Build a float view directly into FCurveSkinningData::Points without copying.
	// FVector3f is 3 contiguous packed floats (12 bytes, no padding) — safe to reinterpret.
	// The FCurveSkinningData is owned by FGroomAssetRenderData and outlives this proxy.
	RestPositions = TConstArrayView<float>(
		reinterpret_cast<const float*>(InData.Points.GetData()),
		InData.Points.Num() * CURVESKINNING_FLOATS_PER_POINT);
}
