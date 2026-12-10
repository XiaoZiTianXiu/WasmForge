// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"

#include "SupressWarnings.h"

MH_DISABLE_EIGEN_WARNINGS
#include "Eigen/Dense"
MH_ENABLE_WARNINGS

#define UE_API METAHUMANPIPELINECORE_API

namespace UE::MetaHuman::Pipeline
{
	class FHyprsenseUtils
	{
	protected:

		using Matrix23f = Eigen::Matrix<float, 2, 3>;
		using Matrix32f = Eigen::Matrix<float, 3, 2>;
		using Matrix33f = Eigen::Matrix<float, 3, 3>;

		struct Bbox
		{
			float X1, Y1;
			float X2, Y2;
			float Score;
			float Area;
		};

		enum class PartType : uint8
		{
			FaceDetector,
			SparseTracker,
			PartwiseTracker
		};

		uint32 DetectorInputSizeX = 300;
		uint32 DetectorInputSizeY = 300;

		UE_API Matrix23f GetTransformFromBbox(const Bbox& InBbox, int32 InImageWidth, int32 InImageHeight, int32 InCropBoxSize, float InRotation, bool bInFlip, PartType InPartType) const;

		UE_API TArray<float, TAlignedHeapAllocator<64>> WarpAffineBilinear(const uint8* InSrcImage, int32 InSrcWidth, int32 InSrcHeight, const Matrix23f& InTransform, int32 InTargetWidth, int32 InTargetHeight, bool bInIsDetector) const;

		UE_API TArray<Bbox> HardNMS(const TArray<float, TAlignedHeapAllocator<64>>& InScores, const TArray<float, TAlignedHeapAllocator<64>>& InBoxes, float InIouThreshold, float InProbThreshold, int32 InTotalSize, int32 InTopK = -1) const;
		UE_API float IOU(const Bbox& InBox1, const Bbox& InBox2) const;
	};
};

#undef UE_API