// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "openxr/openxr.h"

// =====================================================================================
// Inline declarations for OpenXR extensions that are not yet present in the bundled
// OpenXR 1.1.46 SDK headers shipped under Engine/Source/ThirdParty/OpenXR/include.
//
// Every block below is wrapped in `#ifndef XR_EXT_<name>` so that as soon as the
// bundled SDK is updated to a version that ships these extensions, the entire block
// collapses to nothing and the canonical SDK definitions take over with zero churn
// in the rest of the plugin.
//
// All type names, struct layouts, structure-type values, result codes and PFN
// signatures below are transcribed from the Khronos OpenXR registry at:
//
//     https://github.com/KhronosGroup/OpenXR-SDK/blob/main/specification/registry/xr.xml
//
// Extension numbers:
//   * XR_EXT_render_model              -> number = 301  -> base offset 1000300000
//   * XR_EXT_interaction_render_model  -> number = 302  -> base offset 1000301000
//
// Note: the registry references `XrUuidEXT`, but that name is an alias of the core
// `XrUuid` type (introduced in OpenXR 1.1, already present in the bundled header).
// We use the core `XrUuid` directly and intentionally do not re-declare any alias.
// =====================================================================================


// -------------------------------------------------------------------------------------
// XR_EXT_render_model
// -------------------------------------------------------------------------------------
#ifndef XR_EXT_render_model
#define XR_EXT_render_model 1

#define XR_EXT_render_model_SPEC_VERSION		1
#define XR_EXT_RENDER_MODEL_EXTENSION_NAME		"XR_EXT_render_model"

#define XR_NULL_RENDER_MODEL_ID_EXT				0
#define XR_MAX_RENDER_MODEL_ASSET_NODE_NAME_SIZE_EXT 64

XR_DEFINE_ATOM(XrRenderModelIdEXT)
XR_DEFINE_HANDLE(XrRenderModelEXT)
XR_DEFINE_HANDLE(XrRenderModelAssetEXT)

// XrStructureType extensions (extension number 301, base offset 1000300000)
#define XR_TYPE_RENDER_MODEL_CREATE_INFO_EXT				((XrStructureType)1000300000)
#define XR_TYPE_RENDER_MODEL_PROPERTIES_GET_INFO_EXT		((XrStructureType)1000300001)
#define XR_TYPE_RENDER_MODEL_PROPERTIES_EXT					((XrStructureType)1000300002)
#define XR_TYPE_RENDER_MODEL_SPACE_CREATE_INFO_EXT			((XrStructureType)1000300003)
#define XR_TYPE_RENDER_MODEL_STATE_GET_INFO_EXT				((XrStructureType)1000300004)
#define XR_TYPE_RENDER_MODEL_STATE_EXT						((XrStructureType)1000300005)
#define XR_TYPE_RENDER_MODEL_ASSET_CREATE_INFO_EXT			((XrStructureType)1000300006)
#define XR_TYPE_RENDER_MODEL_ASSET_DATA_GET_INFO_EXT		((XrStructureType)1000300007)
#define XR_TYPE_RENDER_MODEL_ASSET_DATA_EXT					((XrStructureType)1000300008)

// XrResult error codes (negative offsets from base)
#define XR_ERROR_RENDER_MODEL_ID_INVALID_EXT				((XrResult)-1000300000)
#define XR_ERROR_RENDER_MODEL_ASSET_UNAVAILABLE_EXT			((XrResult)-1000300001)
#define XR_ERROR_RENDER_MODEL_GLTF_EXTENSION_REQUIRED_EXT	((XrResult)-1000300002)

typedef struct XrRenderModelCreateInfoEXT {
	XrStructureType					type;
	const void*						next;
	XrRenderModelIdEXT				renderModelId;
	uint32_t						gltfExtensionCount;
	const char* const*				gltfExtensions;
} XrRenderModelCreateInfoEXT;

typedef struct XrRenderModelPropertiesGetInfoEXT {
	XrStructureType					type;
	const void*						next;
} XrRenderModelPropertiesGetInfoEXT;

typedef struct XrRenderModelPropertiesEXT {
	XrStructureType					type;
	void*							next;
	XrUuid							cacheId;
	uint32_t						animatableNodeCount;
} XrRenderModelPropertiesEXT;

typedef struct XrRenderModelAssetCreateInfoEXT {
	XrStructureType					type;
	const void*						next;
	XrUuid							cacheId;
} XrRenderModelAssetCreateInfoEXT;

typedef struct XrRenderModelAssetDataGetInfoEXT {
	XrStructureType					type;
	const void*						next;
} XrRenderModelAssetDataGetInfoEXT;

typedef struct XrRenderModelAssetDataEXT {
	XrStructureType					type;
	void*							next;
	uint32_t						bufferCapacityInput;
	uint32_t						bufferCountOutput;
	uint8_t*						buffer;
} XrRenderModelAssetDataEXT;

typedef struct XrRenderModelSpaceCreateInfoEXT {
	XrStructureType					type;
	const void*						next;
	XrRenderModelEXT				renderModel;
} XrRenderModelSpaceCreateInfoEXT;

typedef struct XrRenderModelStateGetInfoEXT {
	XrStructureType					type;
	const void*						next;
	XrTime							displayTime;
} XrRenderModelStateGetInfoEXT;

typedef struct XrRenderModelNodeStateEXT {
	XrPosef							nodePose;
	XrBool32						isVisible;
} XrRenderModelNodeStateEXT;

typedef struct XrRenderModelStateEXT {
	XrStructureType					type;
	void*							next;
	uint32_t						nodeStateCount;
	XrRenderModelNodeStateEXT*		nodeStates;
} XrRenderModelStateEXT;

typedef XrResult (XRAPI_PTR* PFN_xrCreateRenderModelEXT)(
	XrSession							session,
	const XrRenderModelCreateInfoEXT*	createInfo,
	XrRenderModelEXT*					renderModel);

typedef XrResult (XRAPI_PTR* PFN_xrDestroyRenderModelEXT)(
	XrRenderModelEXT					renderModel);

typedef XrResult (XRAPI_PTR* PFN_xrGetRenderModelPropertiesEXT)(
	XrRenderModelEXT							renderModel,
	const XrRenderModelPropertiesGetInfoEXT*	getInfo,
	XrRenderModelPropertiesEXT*					properties);

typedef XrResult (XRAPI_PTR* PFN_xrCreateRenderModelSpaceEXT)(
	XrSession								session,
	const XrRenderModelSpaceCreateInfoEXT*	createInfo,
	XrSpace*								space);

typedef XrResult (XRAPI_PTR* PFN_xrCreateRenderModelAssetEXT)(
	XrSession								session,
	const XrRenderModelAssetCreateInfoEXT*	createInfo,
	XrRenderModelAssetEXT*					asset);

typedef XrResult (XRAPI_PTR* PFN_xrDestroyRenderModelAssetEXT)(
	XrRenderModelAssetEXT					asset);

typedef XrResult (XRAPI_PTR* PFN_xrGetRenderModelAssetDataEXT)(
	XrRenderModelAssetEXT						asset,
	const XrRenderModelAssetDataGetInfoEXT*		getInfo,
	XrRenderModelAssetDataEXT*					buffer);

typedef XrResult (XRAPI_PTR* PFN_xrGetRenderModelStateEXT)(
	XrRenderModelEXT					renderModel,
	const XrRenderModelStateGetInfoEXT*	getInfo,
	XrRenderModelStateEXT*				state);

#endif // XR_EXT_render_model


// -------------------------------------------------------------------------------------
// XR_EXT_interaction_render_model
// -------------------------------------------------------------------------------------
#ifndef XR_EXT_interaction_render_model
#define XR_EXT_interaction_render_model 1

#define XR_EXT_interaction_render_model_SPEC_VERSION	1
#define XR_EXT_INTERACTION_RENDER_MODEL_EXTENSION_NAME	"XR_EXT_interaction_render_model"

// XrStructureType extensions (extension number 302, base offset 1000301000)
// Note: offset 1 (XR_TYPE_INTERACTION_RENDER_MODEL_SUBACTION_PATH_INFO_EXT) is intentionally
// omitted — the corresponding struct is only used by xrEnumerateRenderModelSubactionPathsEXT,
// whose `info` parameter is registry-marked optional="true" and which we type as `const void*`
// below. v1.1 animation work should restore the struct + replace the void* typing.
#define XR_TYPE_INTERACTION_RENDER_MODEL_IDS_ENUMERATE_INFO_EXT			((XrStructureType)1000301000)
#define XR_TYPE_EVENT_DATA_INTERACTION_RENDER_MODELS_CHANGED_EXT		((XrStructureType)1000301002)
#define XR_TYPE_INTERACTION_RENDER_MODEL_TOP_LEVEL_USER_PATH_GET_INFO_EXT ((XrStructureType)1000301003)

// XrResult error code (extension 302, offset 0)
#define XR_ERROR_NOT_INTERACTION_RENDER_MODEL_EXT						((XrResult)-1000301000)

typedef struct XrInteractionRenderModelIdsEnumerateInfoEXT {
	XrStructureType					type;
	const void*						next;
} XrInteractionRenderModelIdsEnumerateInfoEXT;

typedef struct XrInteractionRenderModelTopLevelUserPathGetInfoEXT {
	XrStructureType					type;
	const void*						next;
	uint32_t						topLevelUserPathCount;
	const XrPath*					topLevelUserPaths;
} XrInteractionRenderModelTopLevelUserPathGetInfoEXT;

typedef struct XrEventDataInteractionRenderModelsChangedEXT {
	XrStructureType					type;
	const void*						next;
} XrEventDataInteractionRenderModelsChangedEXT;

typedef XrResult (XRAPI_PTR* PFN_xrEnumerateInteractionRenderModelIdsEXT)(
	XrSession											session,
	const XrInteractionRenderModelIdsEnumerateInfoEXT*	getInfo,
	uint32_t											renderModelIdCapacityInput,
	uint32_t*											renderModelIdCountOutput,
	XrRenderModelIdEXT*									renderModelIds);

// TODO (v1.1 animation work): when xrEnumerateRenderModelSubactionPathsEXT is actually called,
// declare XrInteractionRenderModelSubactionPathInfoEXT (XR_TYPE offset=1) and tighten this
// `const void*` to `const XrInteractionRenderModelSubactionPathInfoEXT*` for type safety.
typedef XrResult (XRAPI_PTR* PFN_xrEnumerateRenderModelSubactionPathsEXT)(
	XrRenderModelEXT									renderModel,
	const void*											info,
	uint32_t											pathCapacityInput,
	uint32_t*											pathCountOutput,
	XrPath*												paths);

typedef XrResult (XRAPI_PTR* PFN_xrGetRenderModelPoseTopLevelUserPathEXT)(
	XrRenderModelEXT											renderModel,
	const XrInteractionRenderModelTopLevelUserPathGetInfoEXT*	info,
	XrPath*														topLevelUserPath);

#endif // XR_EXT_interaction_render_model
