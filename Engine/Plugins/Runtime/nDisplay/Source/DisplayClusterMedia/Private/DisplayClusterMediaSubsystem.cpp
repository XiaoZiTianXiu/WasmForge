// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterMediaSubsystem.h"

#include "DisplayClusterEnums.h"
#include "DisplayClusterMediaCVars.h"
#include "DisplayClusterScriptErrors.h"
#include "IDisplayCluster.h"
#include "IDisplayClusterMediaDevices.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DisplayClusterMediaSubsystem)


TArray<FDisplayClusterMediaDeviceInfo> UDisplayClusterMediaSubsystem::GetMediaDevices() const
{
	TArray<FDisplayClusterMediaDeviceInfo> Devices;

	// Devices are created and ticked on the game thread
	if (!IsInGameThread())
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("GetMediaDevices must be called from the game thread"));
		return Devices;
	}

	if (const IDisplayClusterMediaDevices* const MediaDevices = IDisplayClusterMediaDevices::Get())
	{
		MediaDevices->GetDevices(Devices);
	}

	return Devices;
}

void UDisplayClusterMediaSubsystem::StopMediaDevice(const FString& MediaId)
{
	if (IDisplayClusterMediaDevices* const MediaDevices = FindDevicesForRequest(TEXT("StopMediaDevice"), MediaId))
	{
		if (MediaDevices->IsSynchronizedCapture(MediaId))
		{
			UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("StopMediaDevice: '%s' is a synchronized capture (its media output has a synchronization policy); stopping one synchronized capture would stall the others; stop them all by quitting the node"), *MediaId));
			return;
		}

		MediaDevices->SetDeviceStoppedByRequest(MediaId, true);
	}
}

void UDisplayClusterMediaSubsystem::StartMediaDevice(const FString& MediaId)
{
	if (IDisplayClusterMediaDevices* const MediaDevices = FindDevicesForRequest(TEXT("StartMediaDevice"), MediaId))
	{
		MediaDevices->SetDeviceStoppedByRequest(MediaId, false);
	}
}

IDisplayClusterMediaDevices* UDisplayClusterMediaSubsystem::FindDevicesForRequest(const TCHAR* FunctionName, const FString& MediaId) const
{
	using UE::DisplayCluster::Script::RaiseError;

	if (!IsInGameThread())
	{
		RaiseError(FString::Printf(TEXT("%s must be called from the game thread"), FunctionName));
		return nullptr;
	}

	if (!IDisplayCluster::IsAvailable() || IDisplayCluster::Get().GetOperationMode() != EDisplayClusterOperationMode::Cluster)
	{
		RaiseError(FString::Printf(TEXT("%s: not in an nDisplay cluster session (media devices exist only on -game nodes launched with -dc_cluster)"), FunctionName));
		return nullptr;
	}

	if (!CVarMediaEnabled.GetValueOnGameThread())
	{
		RaiseError(FString::Printf(TEXT("%s: nDisplay media is disabled (nDisplay.Media.Enabled is 0)"), FunctionName));
		return nullptr;
	}

	IDisplayClusterMediaDevices* const MediaDevices = IDisplayClusterMediaDevices::Get();
	if (MediaDevices == nullptr || !MediaDevices->HasDevice(MediaId))
	{
		RaiseError(FString::Printf(TEXT("%s: unknown media device '%s'; get_media_devices() lists this node's devices (empty until the first frame is rendered)"), FunctionName, *MediaId));
		return nullptr;
	}

	return MediaDevices;
}
