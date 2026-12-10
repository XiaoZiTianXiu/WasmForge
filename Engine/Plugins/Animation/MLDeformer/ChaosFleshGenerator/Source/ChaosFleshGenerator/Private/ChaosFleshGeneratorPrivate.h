// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/ContainersFwd.h"
#include "GeometryCollection/ManagedArray.h"

class FFleshCollection;
class USkinnedAsset;
class UFleshAsset;
class UGeometryCache;
class USkeletalMesh;
class FSkeletalMeshLODRenderData;

DECLARE_LOG_CATEGORY_EXTERN(LogChaosFleshGeneratorPrivate, Log, All);


namespace UE::Chaos::FleshGenerator
{
	namespace Private
	{
		class FTimeScope
		{
			FString Name;
			FDateTime StartTime;
		public:
			explicit FTimeScope(FString InName);
			~FTimeScope();
		};

		TArray<int32> ParseFrames(const FString& FramesString);

		TArray<int32> Range(int32 End);

		TOptional<TArray<int32>> GetMeshImportVertexMap(const USkinnedAsset& SkinnedMeshAsset, const UFleshAsset& FleshAsset);
	};
};