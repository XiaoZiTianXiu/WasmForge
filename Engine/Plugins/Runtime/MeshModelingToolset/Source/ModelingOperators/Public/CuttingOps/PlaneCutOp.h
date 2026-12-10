// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Util/ProgressCancel.h"
#include "ModelingOperators.h"

#define UE_API MODELINGOPERATORS_API


namespace UE
{
namespace Geometry
{


class FPlaneCutOp : public FDynamicMeshOperator
{
public:
	virtual ~FPlaneCutOp() = default;

	// inputs
	FVector3d LocalPlaneOrigin, LocalPlaneNormal;
	bool bFillCutHole = true;
	bool bFillSpans = false;
	bool bKeepBothHalves = false;
	bool bSimplifyAlongNewEdges = true;
	double CutPlaneLocalThickness = 0; // plane thickness in the local space of the mesh
	double UVScaleFactor = 0;
	static UE_API const FName ObjectIndexAttribute;
	TSharedPtr<const FDynamicMesh3, ESPMode::ThreadSafe> OriginalMesh;

	UE_API void SetTransform(const FTransformSRT3d& Transform);

	//
	// FDynamicMeshOperator implementation
	// 

	UE_API virtual void CalculateResult(FProgressCancel* Progress) override;
};

} // end namespace UE::Geometry
} // end namespace UE

#undef UE_API
