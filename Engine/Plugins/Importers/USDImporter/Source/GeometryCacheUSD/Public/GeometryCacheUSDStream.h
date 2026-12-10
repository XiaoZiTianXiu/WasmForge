// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GeometryCacheStreamBase.h"
#include "GeometryCacheTrackUSDTypes.h"

#include <atomic>

class UGeometryCacheTrackUsd;

class FGeometryCacheUsdStream : public FGeometryCacheStreamBase
{
public:
	FGeometryCacheUsdStream(UGeometryCacheTrackUsd* InUsdTrack, FReadUsdMeshFunction InReadFunc);

	//~ Begin IGeometryCacheStream Interface
	virtual bool GetFrameData(int32 FrameIndex, FGeometryCacheMeshData& OutMeshData) override;
	virtual void UpdateRequestStatus(TArray<int32>& OutFramesCompleted) override;
	//~ End IGeometryCacheStream Interface

protected:
	virtual void PrepareRead() override;
	virtual void GetMeshData(int32 FrameIndex, int32 ConcurrencyIndex, FGeometryCacheMeshData& OutMeshData) override;

	UGeometryCacheTrackUsd* UsdTrack;
	FReadUsdMeshFunction ReadFunc;
	std::atomic<bool> bReadyForRead;
};
