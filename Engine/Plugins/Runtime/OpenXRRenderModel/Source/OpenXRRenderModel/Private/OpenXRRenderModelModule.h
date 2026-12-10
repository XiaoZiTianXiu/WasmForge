// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IOpenXRRenderModelModule.h"
#include "IOpenXRExtensionPlugin.h"
#include "OpenXRRenderModelCache.h"
#include "OpenXRRenderModelPfns.h"
#include "UObject/GCObject.h"
#include "UObject/ObjectPtr.h"

class FOpenXRRenderModelLoader;
class UMaterialInterface;

class FOpenXRRenderModelModule
	: public IOpenXRRenderModelModule
	, public IOpenXRExtensionPlugin
	, public FGCObject
{
public:
	// Defined in the .cpp where FOpenXRRenderModelCache / FOpenXRRenderModelLoader are complete
	// types, so TUniquePtr's deleter sees them.
	FOpenXRRenderModelModule();
	virtual ~FOpenXRRenderModelModule();

	// FGCObject keeps ParentPbrMaterial reachable without AddToRoot so ShutdownModule can null
	// the handle without dereferencing it (the plugin package may already be unmounted).
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FOpenXRRenderModelModule"); }

	static FOpenXRRenderModelModule* Get();

	// IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	// IOpenXRRenderModelModule
	virtual bool IsExtensionEnabled() const override { return bIsAvailable; }

	// IOpenXRExtensionPlugin
	virtual FString GetDisplayName() override { return TEXT("OpenXRRenderModel"); }
	virtual bool GetOptionalExtensions(TArray<const ANSICHAR*>& OutExtensions) override;
	virtual void PostCreateInstance(XrInstance InInstance) override;
	virtual void PostCreateSession(XrSession InSession) override;
	virtual void OnDestroySession(XrSession InSession) override;
	virtual void OnEvent(XrSession InSession, const XrEventDataBaseHeader* InHeader) override;
	virtual void UpdateDeviceLocations(XrSession InSession, XrTime DisplayTime, XrSpace TrackingSpace) override;
	virtual UPrimitiveComponent* CreateControllerModelComponent(
		XrInstance Instance, XrPath InteractionProfile, XrPath DevicePath, XrSpace DeviceSpace,
		AActor* Owner, EObjectFlags Flags) override;

private:
	void ResolveAllPfns(XrInstance Instance);
	void EnsureParentMaterialLoaded();

	XrInstance                           Instance          = XR_NULL_HANDLE;
	XrSession                            Session           = XR_NULL_HANDLE;
	FOpenXRRenderModelPfns               Pfns;
	TUniquePtr<FOpenXRRenderModelLoader> Loader;
	TUniquePtr<FOpenXRRenderModelCache>  Cache;
	bool                                 bIsAvailable      = false;

	TObjectPtr<UMaterialInterface>       ParentPbrMaterial = nullptr;

	XrTime                               LastDisplayTime   = 0;
	XrSpace                              LastTrackingSpace = XR_NULL_HANDLE;

	XrPath                               LeftHandPath      = XR_NULL_PATH;
	XrPath                               RightHandPath     = XR_NULL_PATH;

	// Devices whose first bake had no valid VALID-flag tracking. UpdateDeviceLocations polls the
	// grip XrSpace each frame; once VALID it broadcasts OnXRInteractionProfileChanged, which
	// re-enters CreateControllerModelComponent.
	TMap<FOpenXRRenderModelCacheKey, XrSpace> DeferredDeviceSpaces;

	// Keys for which we've already broadcast a retry. Breaks the defer/broadcast loop if the
	// retry still can't resolve. Cleared on session destroy.
	TSet<FOpenXRRenderModelCacheKey> AlreadyBroadcastForKey;
};
