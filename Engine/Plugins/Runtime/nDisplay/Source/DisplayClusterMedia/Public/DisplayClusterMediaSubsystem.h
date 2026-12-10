// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/EngineSubsystem.h"
#include "UObject/ObjectPtr.h"

#include "DisplayClusterMediaSubsystem.generated.h"

class IDisplayClusterMediaDevices;

/** Whether an nDisplay media device sends (capture) or receives (input) media. */
UENUM(BlueprintType)
enum class EDisplayClusterMediaDeviceKind : uint8
{
	Capture,
	Input
};

/** What an nDisplay media device captures from or renders into. */
UENUM(BlueprintType)
enum class EDisplayClusterMediaDeviceOwner : uint8
{
	Backbuffer,
	Viewport,
	ICVFXCamera,
	/** A bloom map: the stage's (empty OwnerId) or an ICVFX camera's (OwnerId is the camera's unique id) */
	BloomMap
};

/** Runtime state of an nDisplay media device. */
UENUM(BlueprintType)
enum class EDisplayClusterMediaDeviceState : uint8
{
	Running,
	/** Not running and not stopped by script; nDisplay restarts captures and inputs that stop or fail on their own. */
	Stopped,
	Error,
	/** Stopped by UDisplayClusterMediaSubsystem::StopMediaDevice; stays stopped until StartMediaDevice. */
	StoppedByScript
};

/** One media capture or input of this cluster node, as returned by UDisplayClusterMediaSubsystem::GetMediaDevices. */
USTRUCT(BlueprintType)
struct DISPLAYCLUSTERMEDIA_API FDisplayClusterMediaDeviceInfo
{
	GENERATED_BODY()

	/** Id accepted by StopMediaDevice/StartMediaDevice. */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay|Media")
	FString MediaId;

	UPROPERTY(BlueprintReadOnly, Category = "NDisplay|Media")
	EDisplayClusterMediaDeviceKind Kind = EDisplayClusterMediaDeviceKind::Capture;

	UPROPERTY(BlueprintReadOnly, Category = "NDisplay|Media")
	EDisplayClusterMediaDeviceOwner OwnerType = EDisplayClusterMediaDeviceOwner::Backbuffer;

	/** Viewport id, ICVFX camera component name, the node id for a backbuffer, or the camera id of a camera's bloom map. */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay|Media")
	FString OwnerId;

	UPROPERTY(BlueprintReadOnly, Category = "NDisplay|Media")
	FString NodeId;

	/** Tile position in the split layout; (-1,-1) for full-frame media. */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay|Media")
	FIntPoint Tile = FIntPoint(-1, -1);

	UPROPERTY(BlueprintReadOnly, Category = "NDisplay|Media")
	EDisplayClusterMediaDeviceState State = EDisplayClusterMediaDeviceState::Stopped;

	/** The UMediaOutput (capture) or UMediaSource (input) the device runs: a runtime copy of the config's media object. */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay|Media")
	TObjectPtr<UObject> MediaObject = nullptr;
};

/**
 * Script API for the nDisplay media captures and inputs of the running cluster node (works in -game render nodes).
 * nDisplay creates the devices from the stage's media settings when the first frame is rendered in a cluster session
 * (-dc_cluster), unless nDisplay.Media.Enabled is 0. Call from the game thread. Runtime state only: nothing is transacted.
 */
UCLASS()
class DISPLAYCLUSTERMEDIA_API UDisplayClusterMediaSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()

public:

	/** Media captures and inputs of this cluster node, captures first. Empty outside a cluster session, when nDisplay
	 *  media is disabled, and until the first frame is rendered in a cluster session. */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Media")
	TArray<FDisplayClusterMediaDeviceInfo> GetMediaDevices() const;

	/** Stops a capture or input and keeps it stopped (suppresses nDisplay's automatic restart) until StartMediaDevice.
	 *  Stopping a device that is already stopped by script does nothing.
	 *  Raises if not in a cluster session, nDisplay media is disabled, or MediaId is unknown, and for a capture whose
	 *  media output has a synchronization policy: stopping one synchronized capture would stall the others. */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Media")
	void StopMediaDevice(const FString& MediaId);

	/** Starts a capture or input and re-enables nDisplay's automatic restart. Starting a running device does nothing.
	 *  Raises if not in a cluster session, nDisplay media is disabled, or MediaId is unknown. */
	UFUNCTION(meta = (PythonCallable), Category = "NDisplay|Media")
	void StartMediaDevice(const FString& MediaId);

private:

	/** The module's devices if MediaId can be stopped or started now; otherwise raises and returns null. */
	IDisplayClusterMediaDevices* FindDevicesForRequest(const TCHAR* FunctionName, const FString& MediaId) const;
};
