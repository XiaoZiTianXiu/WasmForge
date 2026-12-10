// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Dataflow/OpenVDB.h"
#include "Math/UnrealMath.h"
#include "Containers/UnrealString.h"

class UVolumeTexture;

namespace UE::DataflowVolume::Private
{
	/* --------------------------------------------------------------------------------------------------------------- */
	/* FDataflowVolumeImpl */
	/* --------------------------------------------------------------------------------------------------------------- */
	class FDataflowVolumeImpl
	{
	private:
		openvdb::GridBase::Ptr BaseGrid;

	public:
		bool IsGridEmpty() const;

		FVector GetVoxelSize() const;

		FString GetGridName() const;

		int32 GetActiveVoxelCount() const;

		virtual void GetActiveVoxels(const float InIsovalue, TArray<FBox>& OutActiveVoxels, bool bInteriorMaskOnly = false) const = 0;

		virtual FBox GetVolumeBoundingBox() const = 0;

		FIntVector3 GetActiveVoxelDim() const;

		FBox GetActiveVoxelBoundingBox() const;

		FTransform GetGridTransform() const;

		virtual FString VolumeInfo() const;

		virtual ~FDataflowVolumeImpl() {}

		virtual bool CreateVolumeTexture(UVolumeTexture* InVolumeTexture) const = 0;

	protected:
		void SetGrid(const openvdb::GridBase::Ptr& InGrid, const FString& InGridName);
	};
}