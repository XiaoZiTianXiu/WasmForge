// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenXRRenderModelLoader.h"
#include "Logging/LogMacros.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenXRRenderModelLoader, Log, All);

namespace
{
	bool IsTransient(XrResult R)
	{
		return R == XR_ERROR_RENDER_MODEL_ASSET_UNAVAILABLE_EXT
			|| R == XR_ERROR_RENDER_MODEL_ID_INVALID_EXT;
	}

	// Destroys the asset handle before returning.
	XrResult LoadOneAsset(
		const FOpenXRRenderModelPfns& Pfns,
		XrSession Session,
		XrRenderModelEXT Model,
		const XrUuid& CacheId,
		TArray<uint8>& OutBytes)
	{
		OutBytes.Reset();

		XrRenderModelAssetCreateInfoEXT AssetCreate{};
		AssetCreate.type    = XR_TYPE_RENDER_MODEL_ASSET_CREATE_INFO_EXT;
		AssetCreate.cacheId = CacheId;
		XrRenderModelAssetEXT Asset = XR_NULL_HANDLE;
		const XrResult AssetCreateR = Pfns.xrCreateRenderModelAssetEXT(Session, &AssetCreate, &Asset);
		if (XR_FAILED(AssetCreateR))
		{
			return AssetCreateR;
		}

		XrRenderModelAssetDataGetInfoEXT DataGetInfo{};
		DataGetInfo.type = XR_TYPE_RENDER_MODEL_ASSET_DATA_GET_INFO_EXT;
		XrRenderModelAssetDataEXT DataInfo{};
		DataInfo.type = XR_TYPE_RENDER_MODEL_ASSET_DATA_EXT;
		const XrResult SizeR = Pfns.xrGetRenderModelAssetDataEXT(Asset, &DataGetInfo, &DataInfo);
		if (XR_FAILED(SizeR))
		{
			Pfns.xrDestroyRenderModelAssetEXT(Asset);
			return SizeR;
		}
		if (DataInfo.bufferCountOutput == 0)
		{
			Pfns.xrDestroyRenderModelAssetEXT(Asset);
			return XR_ERROR_RENDER_MODEL_ASSET_UNAVAILABLE_EXT;
		}

		OutBytes.SetNumUninitialized(int32(DataInfo.bufferCountOutput));
		DataInfo.bufferCapacityInput = DataInfo.bufferCountOutput;
		DataInfo.buffer              = OutBytes.GetData();
		const XrResult FetchR = Pfns.xrGetRenderModelAssetDataEXT(Asset, &DataGetInfo, &DataInfo);

		Pfns.xrDestroyRenderModelAssetEXT(Asset);

		if (XR_FAILED(FetchR))
		{
			OutBytes.Reset();
			return FetchR;
		}
		return XR_SUCCESS;
	}
}

XrResult FOpenXRRenderModelLoader::ResolveAndLoadGltfsForDevice(
	XrSession Session, XrPath InteractionProfile, XrPath DevicePath,
	TArray<FOpenXRRenderModelAsset>& OutAssets) const
{
	OutAssets.Reset();

	XrInteractionRenderModelIdsEnumerateInfoEXT EnumInfo{};
	EnumInfo.type = XR_TYPE_INTERACTION_RENDER_MODEL_IDS_ENUMERATE_INFO_EXT;
	uint32_t IdCount = 0;
	if (const XrResult R = Pfns.xrEnumerateInteractionRenderModelIdsEXT(Session, &EnumInfo, 0, &IdCount, nullptr); XR_FAILED(R))
	{
		// Session-not-running is the expected path during shutdown/teardown; demote to Verbose.
		if (R == XR_ERROR_SESSION_NOT_RUNNING)
		{
			UE_LOG(LogOpenXRRenderModelLoader, Verbose, TEXT("xrEnumerateInteractionRenderModelIdsEXT(size) failed: %d"), int32(R));
		}
		else
		{
			UE_LOG(LogOpenXRRenderModelLoader, Warning, TEXT("xrEnumerateInteractionRenderModelIdsEXT(size) failed: %d"), int32(R));
		}
		return R;
	}
	if (IdCount == 0)
	{
		// Runtime returned no IDs — common before action sets are attached. Report as transient
		// so the module's failure path does NOT cache a permanent negative entry.
		return XR_ERROR_RENDER_MODEL_ASSET_UNAVAILABLE_EXT;
	}
	TArray<XrRenderModelIdEXT> AllIds;
	AllIds.SetNumZeroed(int32(IdCount));
	XrResult FetchR = Pfns.xrEnumerateInteractionRenderModelIdsEXT(Session, &EnumInfo, IdCount, &IdCount, AllIds.GetData());
	// Per the OpenXR two-call idiom, the actual count can grow between the size query and the
	// fetch (e.g., a controller connected). Resize to the new count and retry once.
	if (FetchR == XR_ERROR_SIZE_INSUFFICIENT)
	{
		AllIds.SetNumZeroed(int32(IdCount));
		FetchR = Pfns.xrEnumerateInteractionRenderModelIdsEXT(Session, &EnumInfo, IdCount, &IdCount, AllIds.GetData());
	}
	if (XR_FAILED(FetchR))
	{
		UE_LOG(LogOpenXRRenderModelLoader, Warning, TEXT("xrEnumerateInteractionRenderModelIdsEXT(fetch) failed: %d"), int32(FetchR));
		return FetchR;
	}

	// Some runtimes advertise one render model per sub-component; all matching candidates must
	// be composed into one mesh.
	struct FCandidateHandle
	{
		XrRenderModelEXT Model = XR_NULL_HANDLE;
		XrUuid           CacheId = {};
	};
	TArray<FCandidateHandle, TInlineAllocator<8>> Candidates;

	for (const XrRenderModelIdEXT ModelId : AllIds)
	{
		XrRenderModelCreateInfoEXT CreateInfo{};
		CreateInfo.type               = XR_TYPE_RENDER_MODEL_CREATE_INFO_EXT;
		CreateInfo.renderModelId      = ModelId;
		CreateInfo.gltfExtensionCount = 0;
		CreateInfo.gltfExtensions     = nullptr;
		XrRenderModelEXT Model = XR_NULL_HANDLE;
		const XrResult CreateR = Pfns.xrCreateRenderModelEXT(Session, &CreateInfo, &Model);
		if (XR_FAILED(CreateR))
		{
			if (IsTransient(CreateR))
			{
				UE_LOG(LogOpenXRRenderModelLoader, Verbose, TEXT("xrCreateRenderModelEXT transient failure: %d (id=%llu)"), int32(CreateR), uint64(ModelId));
			}
			else
			{
				UE_LOG(LogOpenXRRenderModelLoader, Warning, TEXT("xrCreateRenderModelEXT failed: %d (id=%llu)"), int32(CreateR), uint64(ModelId));
			}
			continue;
		}

		XrPath Filter[1] = { DevicePath };
		XrInteractionRenderModelTopLevelUserPathGetInfoEXT GetInfo{};
		GetInfo.type                  = XR_TYPE_INTERACTION_RENDER_MODEL_TOP_LEVEL_USER_PATH_GET_INFO_EXT;
		GetInfo.topLevelUserPathCount = 1;
		GetInfo.topLevelUserPaths     = Filter;
		XrPath MatchedPath = XR_NULL_PATH;
		const XrResult MatchR = Pfns.xrGetRenderModelPoseTopLevelUserPathEXT(Model, &GetInfo, &MatchedPath);
		if (XR_FAILED(MatchR))
		{
			UE_LOG(LogOpenXRRenderModelLoader, Warning, TEXT("xrGetRenderModelPoseTopLevelUserPathEXT failed: %d"), int32(MatchR));
			Pfns.xrDestroyRenderModelEXT(Model);
			continue;
		}
		if (MatchedPath != DevicePath)
		{
			Pfns.xrDestroyRenderModelEXT(Model);
			continue;
		}

		XrRenderModelPropertiesGetInfoEXT PropsGetInfo{};
		PropsGetInfo.type = XR_TYPE_RENDER_MODEL_PROPERTIES_GET_INFO_EXT;
		XrRenderModelPropertiesEXT Props{};
		Props.type = XR_TYPE_RENDER_MODEL_PROPERTIES_EXT;
		if (const XrResult R = Pfns.xrGetRenderModelPropertiesEXT(Model, &PropsGetInfo, &Props); XR_FAILED(R))
		{
			UE_LOG(LogOpenXRRenderModelLoader, Warning, TEXT("xrGetRenderModelPropertiesEXT failed: %d (id=%llu)"), int32(R), uint64(ModelId));
			Pfns.xrDestroyRenderModelEXT(Model);
			continue;
		}

		FCandidateHandle& Cand = Candidates.Emplace_GetRef();
		Cand.Model   = Model;
		Cand.CacheId = Props.cacheId;
	}

	if (Candidates.Num() == 0)
	{
		// Legit "no model for this device".
		return XR_SUCCESS;
	}

	// XrSpace AND its originating XrRenderModelEXT handle must outlive this function — handle
	// destruction invalidates derived spaces per spec.
	int32 SuccessCount = 0;
	int32 FailCount    = 0;
	XrResult LastFailure = XR_SUCCESS;
	TSet<int32> KeptCandidates;

	for (int32 i = 0; i < Candidates.Num(); ++i)
	{
		const FCandidateHandle& Cand = Candidates[i];

		TArray<uint8> Bytes;
		const XrResult LoadR = LoadOneAsset(Pfns, Session, Cand.Model, Cand.CacheId, Bytes);
		if (XR_FAILED(LoadR) || Bytes.Num() == 0)
		{
			if (IsTransient(LoadR))
			{
				UE_LOG(LogOpenXRRenderModelLoader, Verbose, TEXT("LoadOneAsset transient: %d (candidate %d/%d)"), int32(LoadR), i + 1, Candidates.Num());
			}
			else if (LoadR == XR_ERROR_RENDER_MODEL_GLTF_EXTENSION_REQUIRED_EXT)
			{
				UE_LOG(LogOpenXRRenderModelLoader, Warning,
					TEXT("LoadOneAsset: glTF declares a required extension we do not support (candidate %d/%d)"), i + 1, Candidates.Num());
			}
			else
			{
				UE_LOG(LogOpenXRRenderModelLoader, Warning, TEXT("LoadOneAsset failed: %d (candidate %d/%d)"), int32(LoadR), i + 1, Candidates.Num());
			}
			LastFailure = LoadR;
			++FailCount;
			continue;
		}

		XrRenderModelSpaceCreateInfoEXT SpaceCreate{};
		SpaceCreate.type        = XR_TYPE_RENDER_MODEL_SPACE_CREATE_INFO_EXT;
		SpaceCreate.renderModel = Cand.Model;
		XrSpace ModelSpace = XR_NULL_HANDLE;
		const XrResult SpaceR = Pfns.xrCreateRenderModelSpaceEXT(Session, &SpaceCreate, &ModelSpace);
		if (XR_FAILED(SpaceR) || ModelSpace == XR_NULL_HANDLE)
		{
			UE_LOG(LogOpenXRRenderModelLoader, Warning,
				TEXT("xrCreateRenderModelSpaceEXT failed: %d (candidate %d/%d)"), int32(SpaceR), i + 1, Candidates.Num());
			LastFailure = SpaceR;
			++FailCount;
			continue;
		}

		FOpenXRRenderModelAsset& A = OutAssets.Emplace_GetRef();
		A.Gltf        = MoveTemp(Bytes);
		A.CacheId     = Cand.CacheId;
		A.ModelSpace  = ModelSpace;
		A.ModelHandle = Cand.Model;  // space depends on handle — keep alive.
		A.DebugName   = FString::Printf(TEXT("dev_%llx_prof_%llx_part%d"),
			uint64(DevicePath), uint64(InteractionProfile), i);
		KeptCandidates.Add(i);
		++SuccessCount;
	}

	for (int32 i = 0; i < Candidates.Num(); ++i)
	{
		if (!KeptCandidates.Contains(i))
		{
			Pfns.xrDestroyRenderModelEXT(Candidates[i].Model);
		}
	}

	// Promote to Display only when something failed; routine cache misses log at Verbose.
	if (FailCount > 0)
	{
		UE_LOG(LogOpenXRRenderModelLoader, Display,
			TEXT("ResolveAndLoadGltfsForDevice(dev=%llx, prof=%llx): enumerated %d ids, %d matched, loaded %d, failed %d"),
			uint64(DevicePath), uint64(InteractionProfile), AllIds.Num(), Candidates.Num(), SuccessCount, FailCount);
	}
	else
	{
		UE_LOG(LogOpenXRRenderModelLoader, Verbose,
			TEXT("ResolveAndLoadGltfsForDevice(dev=%llx, prof=%llx): enumerated %d ids, %d matched, loaded %d, failed %d"),
			uint64(DevicePath), uint64(InteractionProfile), AllIds.Num(), Candidates.Num(), SuccessCount, FailCount);
	}

	if (SuccessCount > 0)
	{
		return XR_SUCCESS;
	}
	return LastFailure;
}
