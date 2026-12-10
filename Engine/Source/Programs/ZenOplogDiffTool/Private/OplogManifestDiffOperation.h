// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IZenOplogDiffOperation.h"
#include "Experimental/ZenOplogManifest.h"
#include "Experimental/ZenOplogDiff.h"

class FOplogManifestDiff : public IOplogDiffOperation
{
public:
	FOplogManifestDiff(FString Manifest1, FString Manifest2);
	virtual ~FOplogManifestDiff() = default;
	virtual ERunningState Run() override;

	// Paths to local manifest files
	FString ManifestToDiff1;
	FString ManifestToDiff2;

	UE::FOplogManifest Manifest1;
	UE::FOplogManifest Manifest2;

	// Results of the diff
	UE::FOplogDiffResults DiffResults;

private:
	bool LoadManifests();
};
