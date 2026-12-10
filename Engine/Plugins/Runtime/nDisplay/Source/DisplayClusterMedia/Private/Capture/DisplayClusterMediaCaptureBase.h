// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Common/DisplayClusterMediaBase.h"
#include "DisplayClusterMediaSubsystem.h"
#include "UObject/GCObject.h"

#include "RenderGraphFwd.h"

#include "RHI.h"
#include "RHIResources.h"

class UMediaCapture;
class UMediaOutput;
class UDisplayClusterMediaOutputSynchronizationPolicy;
class IDisplayClusterMediaOutputSynchronizationPolicyHandler;


/**
 * Base media capture adapter class
 */
class FDisplayClusterMediaCaptureBase
	: public FDisplayClusterMediaBase
	, public FGCObject
{
public:

	FDisplayClusterMediaCaptureBase(
		const FString& MediaId,
		const FString& ClusterNodeId,
		UMediaOutput* MediaOutput,
		UDisplayClusterMediaOutputSynchronizationPolicy* SyncPolicy
	);

	virtual ~FDisplayClusterMediaCaptureBase();

public:

	//~ Begin FGCObject interface
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override
	{
		return TEXT("FDisplayClusterMediaCaptureBase");
	}
	//~ End FGCObject interface

public:

	/** Start capturing */
	virtual bool StartCapture();

	/** Stop capturing */
	virtual void StopCapture();

	/** Stops capturing and suppresses the automatic restart until StartByRequest */
	void StopByRequest();

	/** Clears the stop request and starts capturing (does nothing if already capturing) */
	void StartByRequest();

	/** Whether StopByRequest stopped this capture */
	bool IsStoppedByRequest() const
	{
		return bStoppedByRequest;
	}

	/** Script-facing state of this capture */
	EDisplayClusterMediaDeviceState GetDeviceState() const;

	/** Returns the media output this capture runs (a copy of the configured one) */
	UMediaOutput* GetMediaOutput() const
	{
		return MediaOutput;
	}

	/** Returns current media capture device */
	UMediaCapture* GetMediaCapture() const
	{
		return MediaCapture;
	}

	/** Returns the current synchronization policy, if any. */
	UDisplayClusterMediaOutputSynchronizationPolicy* GetSyncPolicy() const
	{
		return SyncPolicy;
	}

protected:

	/** Media capture data */
	struct FMediaOutputTextureInfo
	{
		/** Texture to capture by a media capture device */
		FRDGTextureRef Texture = nullptr;

		/** Subregion to capture */
		FIntRect Region = { FIntPoint::ZeroValue, FIntPoint::ZeroValue };
	};

protected:

	/** PostClusterTick event handler. It's used to restart capturing if needed */
	void OnPostClusterTick();

	/** Re-starts media capturing after failure */
	bool StartMediaCapture();

	/** Passes capture data request to the capture device */
	void ExportMediaData_RenderThread(FRDGBuilder& GraphBuilder, const FMediaOutputTextureInfo& TextureInfo);

	/** Returns capture size (main thread) */
	virtual FIntPoint GetCaptureSize() const = 0;

	/** Whether the exported texture is PQ-encoded first (render thread). Late OCIO decides by default. */
	virtual bool ShouldEncodePQ_RenderThread() const
	{
		return IsTransferPQ(true);
	}

private:

	/** Validate if capture request data is valid */
	bool IsValidRequestData(const FMediaOutputTextureInfo& TextureInfo) const;

private:

	/** Trivial version of FIntPoint so that it can be std::atomic */
	struct FIntSize
	{
		int32 X = 0;
		int32 Y = 0;

		FIntSize(int32 InX, int32 InY) : X(InX), Y(InY) {}
		FIntSize(const FIntPoint& IntPoint) : X(IntPoint.X), Y(IntPoint.Y) {}

		FIntPoint ToIntPoint()
		{
			return FIntPoint(X, Y);
		}
	};

private:

	//~ Begin GC by AddReferencedObjects
	TObjectPtr<UMediaOutput>  MediaOutput;
	TObjectPtr<UMediaCapture> MediaCapture;
	TObjectPtr<UDisplayClusterMediaOutputSynchronizationPolicy> SyncPolicy;
	//~ End GC by AddReferencedObjects

	/** Custom resolution to use on capture side */
	FIntPoint CustomResolution = FIntPoint::ZeroValue;

	/** Used to restart media capture in the case it falls in error */
	bool bWasCaptureStarted = false;

	/** Set by StopByRequest: the capture stays stopped (no automatic restart) */
	bool bStoppedByRequest = false;

	/** Used to control the rate at which we try to restart the capture */
	double LastRestartTimestamp = 0;

	/** Last region size of the texture being exported.Used to restart the capture when in error. */
	std::atomic<FIntSize> LastSrcRegionSize { FIntSize(0,0) };

	/** Render thread only: a failed export was already reported since the last successful one */
	bool bCaptureFailureLogged_RenderThread = false;

	/** Sync policy handler to deal with synchronization logic */
	TSharedPtr<IDisplayClusterMediaOutputSynchronizationPolicyHandler> SyncPolicyHandler;
};
