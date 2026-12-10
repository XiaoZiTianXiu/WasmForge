// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OpenXRCore.h"
#include "IXRSystemAssets.h"
#include "UObject/SoftObjectPtr.h"

class FOpenXRHMD;
class UStaticMesh;

/**
 *
 */
class FOpenXRAssetManager : public IXRSystemAssets
{
public:
	FOpenXRAssetManager(XrInstance Instance, FOpenXRHMD* InHMD);
	virtual ~FOpenXRAssetManager();

public:
	//~ IXRSystemAssets interface 

	virtual bool EnumerateRenderableDevices(TArray<int32>& DeviceListOut) override;
	virtual int32 GetDeviceId(EControllerHand ControllerHand) override;
	virtual UPrimitiveComponent* CreateRenderComponent(const int32 DeviceId, AActor* Owner, EObjectFlags Flags, const bool bForceSynchronous, const FXRComponentLoadComplete& OnLoadComplete) override;
	virtual UPrimitiveComponent* CreateBuiltInRenderComponent(const int32 DeviceId, AActor* Owner, EObjectFlags Flags, const bool bForceSynchronous, const FXRComponentLoadComplete& OnLoadComplete) override;

private:
	// Bundled mesh path — used by the deprecated Engine Assets source. Returns nullptr if no
	// FBX is registered for the given interaction profile / device path.
	UPrimitiveComponent* CreateBuiltInRenderComponentInternal(const int32 DeviceId, AActor* Owner, EObjectFlags Flags);

private:
	FOpenXRHMD* OpenXRHMD;

	XrPath LeftHand;
	XrPath RightHand;
	TMap<TPair<XrPath, XrPath>, FSoftObjectPath> DeviceMeshes;

	// Oculus Quest platforms use different Touch controllers, but share the same interaction profile
	FName Quest1, Quest2;
	TMap<XrPath, FSoftObjectPath> Quest1Meshes, Quest2Meshes;
};