// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StereoReconstructionSystemIngest.h"



class FHMCArchiveIngest
	: public FStereoReconstructionSystemIngest
{
public:
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FHMCArchiveIngest(const FString& InInputDirectory, 
					  bool bInShouldCompressDepthFiles, 
					  bool bInCopyImagesToProject,
					  TRange<float> InDepthDistance,
					  EMetaHumanCaptureDepthPrecisionType InDepthPrecision,
					  EMetaHumanCaptureDepthResolutionType InDepthResolution);
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	virtual ~FHMCArchiveIngest();


private:
	static constexpr int32 DepthSaveNodeCount = 4;
	static constexpr int32 MaxStandardHMCImageSize = 3145728; // Technoprops resolution = 1536 * 2048

protected:
	//~ FCubicCameraSystemIngest interface
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	virtual TResult<void, FMetaHumanCaptureError> IngestFiles(const FStopToken& InStopToken,
													  const FMetaHumanTakeInfo& InTakeInfo,
													  const FCubicTakeInfo& InCubicTakeInfo,
													  const FCameraContextMap& InCameraContextMap,
													  const TMap<FString, FCubicCameraInfo>& InTakeCameras,
		                                              FCameraCalibration& OutDepthCameraCalibration) override;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

};
