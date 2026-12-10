// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

#include "IDisplayClusterMediaDevices.h"

#include "Synchronization/LatencyQueue/DisplayClusterFrameQueue.h"

class ADisplayClusterRootActor;
class FDisplayClusterMediaCaptureBase;
class FDisplayClusterMediaInputBase;
class FSceneViewFamilyContext;
class UDisplayClusterConfigurationClusterNode;
class UDisplayClusterConfigurationViewport;
class UDisplayClusterICVFXCameraComponent;
class UMediaSource;
struct FDisplayClusterConfigurationMediaOutputGroup;
struct FDisplayClusterConfiguration_BloomSettings;


/**
 * Media module
 */
class FDisplayClusterMediaModule
	: public IModuleInterface
	, public IDisplayClusterMediaDevices
{
public:

	FDisplayClusterMediaModule();
	~FDisplayClusterMediaModule() = default;

public:

	//~ Begin IModuleInterface Implementation
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface Implementation

	//~ Begin IDisplayClusterMediaDevices Implementation
	virtual void GetDevices(TArray<FDisplayClusterMediaDeviceInfo>& OutDevices) const override;
	virtual bool HasDevice(const FString& MediaId) const override;
	virtual bool IsSynchronizedCapture(const FString& MediaId) const override;
	virtual bool SetDeviceStoppedByRequest(const FString& MediaId, bool bStopped) override;
	//~ End IDisplayClusterMediaDevices Implementation

protected:

	/** Initialize all media internals (from instance) */
	void InitializeMedia();

	/** Release all media internals */
	void ReleaseMedia();

	/** Start media capture (all sources) */
	void StartCapture();

	/** Stop media capture (all sources) */
	void StopCapture();

	/** Start playing media (all inputs) */
	void PlayMedia();

	/** Stop playing media (all inputs) */
	void StopMedia();

private:

	/** Backbuffer output initializer (full frame) */
	void InitializeBackbufferFullFrameOutput(const UDisplayClusterConfigurationClusterNode* ClusterNode, const FString& RootActorName, const FString& ClusterNodeId);

	/** Backbuffer output initializer (uniform tiles) */
	void InitializeBackbufferUniformTilesOutput(const UDisplayClusterConfigurationClusterNode* ClusterNode, const FString& RootActorName, const FString& ClusterNodeId);

	/** Viewport input initializer */
	void InitializeViewportInput(const UDisplayClusterConfigurationViewport* Viewport, const FString& ViewportId, const FString& RootActorName, const FString& ClusterNodeId);

	/** Viewport output initializer */
	void InitializeViewportOutput(const UDisplayClusterConfigurationViewport* Viewport, const FString& ViewportId, const FString& RootActorName, const FString& ClusterNodeId);

	/** ICVFX camera input initializer (full frame) */
	void InitializeICVFXCameraFullFrameInput(const UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent, const FString& RootActorName, const FString& ClusterNodeId);

	/** ICVFX camera output initializer (full frame) */
	void InitializeICVFXCameraFullFrameOutput(const UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent, const FString& RootActorName, const FString& ClusterNodeId);

	/** ICVFX camera input initializer (uniform tiles) */
	void InitializeICVFXCameraUniformTilesInput(const UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent, const FString& RootActorName, const FString& ClusterNodeId);

	/** ICVFX camera output initializer (uniform tiles) */
	void InitializeICVFXCameraUniformTilesOutput(const UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent, const FString& RootActorName, const FString& ClusterNodeId);

	/** Bloom map output (map nodes) and input (render nodes) initializer, for the ViewPoint's map and with Inner Frustum each ICVFX camera's */
	void InitializeBloomMap(const ADisplayClusterRootActor* RootActor, const FString& RootActorName, const FString& ClusterNodeId);

	/** Creates the node's outputs and input of one bloom map: an ICVFX camera's, or the ViewPoint's for an empty CameraId */
	void InitializeBloomMapMedia(
		const FDisplayClusterConfiguration_BloomSettings& BloomSettings,
		const FString& CameraId,
		const TArray<FDisplayClusterConfigurationMediaOutputGroup>& MediaOutputGroups,
		UMediaSource* MediaSource,
		const FString& RootActorName,
		const FString& ClusterNodeId);

private:

	/** PreSubmitViewFamilies event handler. It's used to initialize media on start. */
	void OnPreSubmitViewFamilies(TArray<FSceneViewFamilyContext*>&);

	/** EnginePreExit event handler */
	void OnEnginePreExit();

private:

	/** Active media capture devices */
	TMap<FString, TSharedPtr<FDisplayClusterMediaCaptureBase>> CaptureDevices;

	/** Active media input devices */
	TMap<FString, TSharedPtr<FDisplayClusterMediaInputBase>> InputDevices;

	/** What a media device captures from or renders into, recorded when the device is created */
	struct FDeviceOwner
	{
		EDisplayClusterMediaDeviceOwner Type = EDisplayClusterMediaDeviceOwner::Backbuffer;

		/** Viewport id, ICVFX camera name, or node id for the backbuffer */
		FString Id;

		/** (-1,-1) for full frame */
		FIntPoint Tile = FIntPoint(-1, -1);
	};

	/** Owner of each capture and input device, by media id */
	TMap<FString, FDeviceOwner> DeviceOwners;

private:

	/** Latency queue */
	TSharedRef<FDisplayClusterFrameQueue> FrameQueue;
};
