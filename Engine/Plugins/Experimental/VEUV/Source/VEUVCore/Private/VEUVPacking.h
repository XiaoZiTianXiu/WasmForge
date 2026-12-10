// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "VEUVVoxelGrid.h"
#include "VEUVCharting.h"

namespace VEUV
{
	class FPacking
	{
	public:
		/**
		 * Reorient the charts to be axis aligned, rotation determined by primary EVs
		 * @param Grid Parent grid
		 * @param SolveContext Solution to orient against
		 * @param Vertices All vertex
		 * @param Faces All faces
		 */
		static void ReorientCharts(
			FVoxelGrid& Grid,
			FGlobalSolveContext& SolveContext,
			const TArray<Eigen::Vector3f>& Vertices,
			const TArray<Eigen::Vector3i>& Faces
		);

		/**
		 * Pack a chart atlas
		 * @param Grid Parent grid
		 * @param SolveContext Solution to pack
		 */
		static void PackCharts(
			FVoxelGrid& Grid,
			FGlobalSolveContext& SolveContext
		);
	};
}
