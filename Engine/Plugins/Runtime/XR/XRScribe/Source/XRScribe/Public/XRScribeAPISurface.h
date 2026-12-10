// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <openxr/openxr.h>

namespace UE::XRScribe
{

class IOpenXRAPILayer;

void BuildFunctionMaps();
void ClearFunctionMaps();

XRAPI_ATTR XrResult XRAPI_CALL xrGetInstanceProcAddr(
	XrInstance  instance,
	const char* name,
	PFN_xrVoidFunction* function);

class IOpenXRAPILayerManager
{
public:
	virtual IOpenXRAPILayer* GetActiveLayer() const = 0;

	virtual void SetFallbackRunMode(int32_t Fallback) = 0;

	virtual bool SetChainedGetProcAddr(PFN_xrGetInstanceProcAddr InChainedGetProcAddr) = 0;
	
	static IOpenXRAPILayerManager& Get();
};

} // namespace UE::XRScribe
