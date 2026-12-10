// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/Function.h"
#include "UObject/WeakObjectPtr.h"

class UGeometryCacheTrackUsd;
struct FGeometryCacheMeshData;

typedef TFunction<bool(const TWeakObjectPtr<UGeometryCacheTrackUsd>, float Time, FGeometryCacheMeshData&)> FReadUsdMeshFunction;
