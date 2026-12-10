// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Core/Types.h"
#include "Math/Point.h"

namespace UE::CADKernel
{

struct FNurbsSurfaceHomogeneousData
{
	bool bSwapUV;
	int32 PoleUCount;
	int32 PoleVCount;

	int32 UDegree;
	int32 VDegree;

	TArray<double> UNodalVector;
	TArray<double> VNodalVector;

	bool bIsRational;
	TArray<double> HomogeneousPoles;
};

struct FNurbsSurfaceData
{
	bool bSwapUV;
	int32 PoleUCount;
	int32 PoleVCount;

	int32 UDegree;
	int32 VDegree;

	TArray<double> UNodalVector;
	TArray<double> VNodalVector;

	// if Weights.Num() == 0  => bIsRational = false
	TArray<double> Weights;
	TArray<FVector> Poles;
};

}