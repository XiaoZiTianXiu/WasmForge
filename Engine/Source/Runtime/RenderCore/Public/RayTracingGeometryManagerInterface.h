// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "RayTracingGeometryManagerTypes.h"
#include "RHI.h"
#include "Containers/ArrayView.h"

#if RHI_RAYTRACING

class FRayTracingGeometry;
class FRHICommandList;
class FRHIComputeCommandList;
enum class ERTAccelerationStructureBuildPriority : uint8;

class IRayTracingGeometryManager
{
public:

	virtual ~IRayTracingGeometryManager() = default;

	virtual RayTracing::FBuildRequestHandle RequestBuildAccelerationStructure(FRayTracingGeometry* InGeometry, ERTAccelerationStructureBuildPriority InPriority, EAccelerationStructureBuildMode InBuildMode) = 0;

	RayTracing::FBuildRequestHandle RequestBuildAccelerationStructure(FRayTracingGeometry* InGeometry, ERTAccelerationStructureBuildPriority InPriority)
	{
		return RequestBuildAccelerationStructure(InGeometry, InPriority, EAccelerationStructureBuildMode::Build);
	}

	virtual void RemoveBuildRequest(RayTracing::FBuildRequestHandle RequestHandle) = 0;
	virtual void BoostPriority(RayTracing::FBuildRequestHandle RequestHandle, float InBoostValue) = 0;
	virtual void ForceBuildIfPending(FRHIComputeCommandList& InCmdList, const TArrayView<const FRayTracingGeometry*> InGeometries) = 0;
	virtual void ProcessBuildRequests(FRHIComputeCommandList& InCmdList, bool bInBuildAll = false) = 0;

	virtual RayTracing::FGeometryHandle RegisterRayTracingGeometry(FRayTracingGeometry* InGeometry) = 0;
	virtual void ReleaseRayTracingGeometryHandle(RayTracing::FGeometryHandle Handle) = 0;

	/*
	* RayTracing::FGeometryGroupHandle is used to group multiple FRayTracingGeometry that are associated with the same asset.
	* For example, the FRayTracingGeometry of all the LODs of UStaticMesh should use the same RayTracing::FGeometryGroupHandle.
	* This grouping is useful to keep track which proxies need to be invalidated when a FRayTracingGeometry is built or made resident.
	*/
	virtual RayTracing::FGeometryGroupHandle RegisterRayTracingGeometryGroup(uint32 NumLODs, uint32 CurrentFirstLODIdx = 0) = 0;
	virtual void ReleaseRayTracingGeometryGroup(RayTracing::FGeometryGroupHandle Handle) = 0;

	virtual void RequestUpdateCachedRenderState(RayTracing::FGeometryGroupHandle InRayTracingGeometryGroupHandle) = 0;

	virtual void RefreshRegisteredGeometry(RayTracing::FGeometryHandle Handle) = 0;

	virtual void PreRender() = 0;
	virtual void Update(FRHICommandList& RHICmdList) = 0;
	virtual void Tick(FRHICommandList& RHICmdList) = 0;

	virtual bool IsGeometryVisible(RayTracing::FGeometryHandle GeometryHandle) const = 0;
	virtual void AddVisibleGeometry(RayTracing::FGeometryHandle GeometryHandle) = 0;

protected:

	static uint32 GetHandleVersion(const RayTracing::FGeometryManagerHandle& Handle)
	{
		return Handle.GetVersion();
	}

	static uint32 GetHandleIndex(const RayTracing::FGeometryManagerHandle& Handle)
	{
		return Handle.GetIndex();
	}

	static RayTracing::FGeometryHandle MakeGeometryHandle(uint32 Version, uint32 Index)
	{
		return RayTracing::FGeometryHandle(RayTracing::FGeometryManagerHandle::Pack(Version, Index));
	}

	static RayTracing::FGeometryGroupHandle MakeGeometryGroupHandle(uint32 Version, uint32 Index)
	{
		return RayTracing::FGeometryGroupHandle(RayTracing::FGeometryManagerHandle::Pack(Version, Index));
	}

	static RayTracing::FBuildRequestHandle MakeBuildRequestHandle(uint32 Version, uint32 Index)
	{
		return RayTracing::FBuildRequestHandle(RayTracing::FGeometryManagerHandle::Pack(Version, Index));
	}

	static uint32 GetNextHandleVersion(uint32 Version)
	{
		return RayTracing::FGeometryManagerHandle::GetNextVersion(Version);
	}
};

extern RENDERCORE_API IRayTracingGeometryManager* GRayTracingGeometryManager;

#endif // RHI_RAYTRACING
