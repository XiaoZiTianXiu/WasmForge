// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenXRRenderModelLoader.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace OpenXRRenderModelLoaderStub
{
	// Globals here are a deliberate, scoped-to-test simplification — automation tests run
	// serially so cross-test contamination is not a concern.
	static TArray<XrRenderModelIdEXT> AdvertisedIds;
	static TMap<XrRenderModelIdEXT, XrPath> ModelIdToUserPath;
	static TArray<uint8> AssetBytes;
	static XrResult ForceCreateModelResult = XR_SUCCESS;
	static XrResult ForceCreateAssetResult = XR_SUCCESS;

	static XrResult XRAPI_PTR EnumerateIds(
		XrSession, const XrInteractionRenderModelIdsEnumerateInfoEXT*,
		uint32_t Cap, uint32_t* Count, XrRenderModelIdEXT* Out)
	{
		*Count = uint32_t(AdvertisedIds.Num());
		if (Cap == 0) return XR_SUCCESS;
		if (Cap < *Count) return XR_ERROR_SIZE_INSUFFICIENT;
		FMemory::Memcpy(Out, AdvertisedIds.GetData(), AdvertisedIds.Num() * sizeof(XrRenderModelIdEXT));
		return XR_SUCCESS;
	}
	static XrResult XRAPI_PTR CreateModel(XrSession, const XrRenderModelCreateInfoEXT* CI, XrRenderModelEXT* Out)
	{
		if (ForceCreateModelResult != XR_SUCCESS) return ForceCreateModelResult;
		*Out = reinterpret_cast<XrRenderModelEXT>(uintptr_t(CI->renderModelId)); // hash-as-handle for tracking
		return XR_SUCCESS;
	}
	static XrResult XRAPI_PTR DestroyModel(XrRenderModelEXT) { return XR_SUCCESS; }
	static XrResult XRAPI_PTR GetUserPath(
		XrRenderModelEXT M, const XrInteractionRenderModelTopLevelUserPathGetInfoEXT* GI, XrPath* Out)
	{
		const XrRenderModelIdEXT Id = XrRenderModelIdEXT(reinterpret_cast<uintptr_t>(M));
		const XrPath* Found = ModelIdToUserPath.Find(Id);
		const XrPath ModelPath = Found ? *Found : XrPath(XR_NULL_PATH);
		*Out = XR_NULL_PATH;
		for (uint32_t i = 0; i < GI->topLevelUserPathCount; ++i)
		{
			if (GI->topLevelUserPaths[i] == ModelPath)
			{
				*Out = ModelPath;
				break;
			}
		}
		return XR_SUCCESS;
	}
	static XrResult XRAPI_PTR GetProps(
		XrRenderModelEXT, const XrRenderModelPropertiesGetInfoEXT*, XrRenderModelPropertiesEXT* Out)
	{
		Out->cacheId = XrUuid{};
		Out->animatableNodeCount = 0;
		return XR_SUCCESS;
	}
	static XrResult XRAPI_PTR CreateAsset(
		XrSession, const XrRenderModelAssetCreateInfoEXT*, XrRenderModelAssetEXT* Out)
	{
		if (ForceCreateAssetResult != XR_SUCCESS) return ForceCreateAssetResult;
		*Out = reinterpret_cast<XrRenderModelAssetEXT>(uintptr_t(1));
		return XR_SUCCESS;
	}
	static XrResult XRAPI_PTR DestroyAsset(XrRenderModelAssetEXT) { return XR_SUCCESS; }
	static XrResult XRAPI_PTR GetData(
		XrRenderModelAssetEXT, const XrRenderModelAssetDataGetInfoEXT*, XrRenderModelAssetDataEXT* Inout)
	{
		Inout->bufferCountOutput = uint32_t(AssetBytes.Num());
		if (Inout->bufferCapacityInput == 0) return XR_SUCCESS;
		if (Inout->bufferCapacityInput < uint32_t(AssetBytes.Num())) return XR_ERROR_SIZE_INSUFFICIENT;
		FMemory::Memcpy(Inout->buffer, AssetBytes.GetData(), AssetBytes.Num());
		return XR_SUCCESS;
	}
	static XrResult XRAPI_PTR CreateSpace(
		XrSession, const XrRenderModelSpaceCreateInfoEXT* CI, XrSpace* Out)
	{
		// Hand out a unique-ish opaque handle so the loader's null check passes; we never call
		// xrLocateSpace on this in tests because the production module owns that step.
		*Out = reinterpret_cast<XrSpace>(uintptr_t(CI->renderModel) ^ uintptr_t(0xDEAD));
		return XR_SUCCESS;
	}

	static FOpenXRRenderModelPfns MakeTable()
	{
		FOpenXRRenderModelPfns P;
		P.xrEnumerateInteractionRenderModelIdsEXT = &EnumerateIds;
		P.xrCreateRenderModelEXT                  = &CreateModel;
		P.xrDestroyRenderModelEXT                 = &DestroyModel;
		P.xrGetRenderModelPoseTopLevelUserPathEXT = &GetUserPath;
		P.xrGetRenderModelPropertiesEXT           = &GetProps;
		P.xrCreateRenderModelAssetEXT             = &CreateAsset;
		P.xrDestroyRenderModelAssetEXT            = &DestroyAsset;
		P.xrGetRenderModelAssetDataEXT            = &GetData;
		P.xrCreateRenderModelSpaceEXT             = &CreateSpace;
		// Unused-in-v1 PFNs intentionally null in the stub.
		return P;
	}

	static void Reset()
	{
		AdvertisedIds.Reset();
		ModelIdToUserPath.Reset();
		AssetBytes.Reset();
		ForceCreateModelResult = XR_SUCCESS;
		ForceCreateAssetResult = XR_SUCCESS;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenXRRenderModelLoaderSuccessPath,
	"OpenXRRenderModel.Loader.SuccessPath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FOpenXRRenderModelLoaderSuccessPath::RunTest(const FString& Parameters)
{
	using namespace OpenXRRenderModelLoaderStub;
	Reset();

	const XrPath LeftHand  = XrPath(0xAAull);
	const XrPath RightHand = XrPath(0xBBull);
	AdvertisedIds = { XrRenderModelIdEXT(1), XrRenderModelIdEXT(2) };
	ModelIdToUserPath.Add(XrRenderModelIdEXT(1), LeftHand);
	ModelIdToUserPath.Add(XrRenderModelIdEXT(2), RightHand);
	const uint8 Magic[] = { 'g','l','T','F', 0x02, 0,0,0 };
	AssetBytes.Append(Magic, sizeof(Magic));

	FOpenXRRenderModelPfns P = MakeTable();
	FOpenXRRenderModelLoader Loader(P);

	TArray<FOpenXRRenderModelAsset> OutAssets;
	const XrResult R = Loader.ResolveAndLoadGltfsForDevice(
		reinterpret_cast<XrSession>(uintptr_t(1)),
		XrPath(0xCCull) /*profile*/,
		RightHand,
		OutAssets);

	TestEqual(TEXT("Result is XR_SUCCESS"), int32(R), int32(XR_SUCCESS));
	TestEqual(TEXT("Returned exactly one matching asset"), OutAssets.Num(), 1);
	if (OutAssets.Num() == 1)
	{
		TestEqual(TEXT("Returned buffer size"), OutAssets[0].Gltf.Num(), int32(AssetBytes.Num()));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenXRRenderModelLoaderAssetUnavailable,
	"OpenXRRenderModel.Loader.AssetUnavailable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FOpenXRRenderModelLoaderAssetUnavailable::RunTest(const FString& Parameters)
{
	using namespace OpenXRRenderModelLoaderStub;
	Reset();
	const XrPath Hand = XrPath(0x10ull);
	AdvertisedIds = { XrRenderModelIdEXT(1) };
	ModelIdToUserPath.Add(XrRenderModelIdEXT(1), Hand);
	ForceCreateAssetResult = XR_ERROR_RENDER_MODEL_ASSET_UNAVAILABLE_EXT;

	FOpenXRRenderModelPfns P = MakeTable();
	FOpenXRRenderModelLoader Loader(P);
	TArray<FOpenXRRenderModelAsset> OutAssets;
	const XrResult R = Loader.ResolveAndLoadGltfsForDevice(
		reinterpret_cast<XrSession>(uintptr_t(1)), XrPath(0), Hand, OutAssets);

	TestEqual(TEXT("Returns transient error code when sole candidate fails"),
		int32(R), int32(XR_ERROR_RENDER_MODEL_ASSET_UNAVAILABLE_EXT));
	TestEqual(TEXT("No assets loaded"), OutAssets.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenXRRenderModelLoaderNoMatch,
	"OpenXRRenderModel.Loader.NoMatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FOpenXRRenderModelLoaderNoMatch::RunTest(const FString& Parameters)
{
	using namespace OpenXRRenderModelLoaderStub;
	Reset();
	const XrPath LeftHand  = XrPath(0xAA);
	const XrPath UnknownHand = XrPath(0xFF);
	AdvertisedIds = { XrRenderModelIdEXT(1) };
	ModelIdToUserPath.Add(XrRenderModelIdEXT(1), LeftHand);

	FOpenXRRenderModelPfns P = MakeTable();
	FOpenXRRenderModelLoader Loader(P);
	TArray<FOpenXRRenderModelAsset> OutAssets;
	const XrResult R = Loader.ResolveAndLoadGltfsForDevice(
		reinterpret_cast<XrSession>(uintptr_t(1)), XrPath(0), UnknownHand, OutAssets);

	TestEqual(TEXT("Returns XR_SUCCESS"), int32(R), int32(XR_SUCCESS));
	TestEqual(TEXT("Empty asset list (no match found)"), OutAssets.Num(), 0);
	return true;
}

#endif
