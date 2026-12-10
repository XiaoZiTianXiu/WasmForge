// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class IDisplayClusterViewport;

/**
* VIOSO projection policy configuration data
*/
struct FViosoPolicyConfiguration
{
	FString OriginCompId;

	FString INIFile;
	FString ChannelName;

	// Calibration file and display segment with geometry
	FString CalibrationFile;
	int32     CalibrationIndex = -1;

	//@todo add more vioso options, if required
	float Gamma = 1.f;

	// How many VIOSO units in meter
	float UnitsInMeter = 1000.f;

	// Allow to use preview mesh
	bool bIsPreviewMeshEnabled = false;

	// Preview mesh dimensions
	int32 PreviewMeshWidth = 100;
	int32 PreviewMeshHeight = 100;

	bool Initialize(const TMap<FString, FString>& InParameters, IDisplayClusterViewport* InViewport);

	/**
	* convert all parameters to string
	*/
	FString ToString(const bool bOnlyGeometryParameters = false) const;
};
