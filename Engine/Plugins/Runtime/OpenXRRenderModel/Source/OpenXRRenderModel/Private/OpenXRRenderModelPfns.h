// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OpenXRRenderModelExt.h"

struct FOpenXRRenderModelPfns
{
	// XR_EXT_render_model
	PFN_xrCreateRenderModelEXT                   xrCreateRenderModelEXT                   = nullptr;
	PFN_xrDestroyRenderModelEXT                  xrDestroyRenderModelEXT                  = nullptr;
	PFN_xrGetRenderModelPropertiesEXT            xrGetRenderModelPropertiesEXT            = nullptr;
	PFN_xrCreateRenderModelAssetEXT              xrCreateRenderModelAssetEXT              = nullptr;
	PFN_xrDestroyRenderModelAssetEXT             xrDestroyRenderModelAssetEXT             = nullptr;
	PFN_xrGetRenderModelAssetDataEXT             xrGetRenderModelAssetDataEXT             = nullptr;
	PFN_xrCreateRenderModelSpaceEXT              xrCreateRenderModelSpaceEXT              = nullptr;

	// XR_EXT_interaction_render_model
	PFN_xrEnumerateInteractionRenderModelIdsEXT  xrEnumerateInteractionRenderModelIdsEXT  = nullptr;
	PFN_xrGetRenderModelPoseTopLevelUserPathEXT  xrGetRenderModelPoseTopLevelUserPathEXT  = nullptr;

	bool AllResolved() const
	{
		return xrCreateRenderModelEXT && xrDestroyRenderModelEXT
			&& xrGetRenderModelPropertiesEXT
			&& xrCreateRenderModelAssetEXT && xrDestroyRenderModelAssetEXT
			&& xrGetRenderModelAssetDataEXT
			&& xrCreateRenderModelSpaceEXT
			&& xrEnumerateInteractionRenderModelIdsEXT
			&& xrGetRenderModelPoseTopLevelUserPathEXT;
	}
};
