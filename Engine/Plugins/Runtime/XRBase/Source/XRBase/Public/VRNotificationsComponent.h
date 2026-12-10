// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// VRNotificationsComponent.h: Component to handle receiving notifications from VR HMD

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "Delegates/Delegate.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"

#include "VRNotificationsComponent.generated.h"

#define UE_API XRBASE_API

class UObject;

class IXRTrackingSystem;

UCLASS(MinimalAPI, Blueprintable, meta = (BlueprintSpawnableComponent), ClassGroup = HeadMountedDisplay)
class UVRNotificationsComponent : public UActorComponent
{
	GENERATED_UCLASS_BODY()

	DECLARE_DYNAMIC_MULTICAST_DELEGATE(FVRNotificationsDelegate);

	UE_DEPRECATED(5.8, "Deprecated, no longer used.")
	UPROPERTY(BlueprintAssignable, meta = (DeprecatedProperty, DeprecationMessage = "Deprecated, no longer used."))
	FVRNotificationsDelegate HMDTrackingInitializingAndNeedsHMDToBeTrackedDelegate;

	UE_DEPRECATED(5.8, "Deprecated, no longer used.")
	UPROPERTY(BlueprintAssignable, meta = (DeprecatedProperty, DeprecationMessage = "Deprecated, no longer used."))
	FVRNotificationsDelegate HMDTrackingInitializedDelegate;

	// This will be called when the XR runtime requests a recenter (such as when a system recenter button is pressed).
	// Whether or not the HMD will actually be recentered on the runtime side depends on the runtime, device, and current tracking space (local/stage).
	// By default, we do not automatically recenter on the application side. Recentering on either the runtime side or application side is sufficient to 
	// recenter the user, and recentering on both sides at once is acceptable.
	UPROPERTY(BlueprintAssignable)
	FVRNotificationsDelegate HMDRecenteredDelegate;

	// This will be called when connection to HMD is lost.  
	UPROPERTY(BlueprintAssignable)
	FVRNotificationsDelegate HMDLostDelegate;

	// This will be called when connection to HMD is restored.  
	UPROPERTY(BlueprintAssignable)
	FVRNotificationsDelegate HMDReconnectedDelegate;

	// This will be called when the user declines to connect the HMD when prompted to do so by a system dialog. (PS4 Only)  
	UPROPERTY(BlueprintAssignable)
	FVRNotificationsDelegate HMDConnectCanceledDelegate;

	// This will be called when the HMD detects that it has been put on by a player.  
	UPROPERTY(BlueprintAssignable)
	FVRNotificationsDelegate HMDPutOnHeadDelegate;

	// This will be called when the HMD detects that it has been taken off by a player (disconnecting the hmd also causes it to register as taken off).  
	UPROPERTY(BlueprintAssignable)
	FVRNotificationsDelegate HMDRemovedFromHeadDelegate;

	// This will be called when the VR system recenters a controller.  
	UPROPERTY(BlueprintAssignable)
	FVRNotificationsDelegate VRControllerRecenteredDelegate;

	// This will be called whenever the tracking origin is altered.
	UPROPERTY(BlueprintAssignable)
	FVRNotificationsDelegate XRTrackingOriginChangedDelegate;

	// This will be called whenever the play area is altered.
	UPROPERTY(BlueprintAssignable)
	FVRNotificationsDelegate XRPlayAreaChangedDelegate;

	// This will be called whenever the interaction profile is altered. 
	UPROPERTY(BlueprintAssignable)
	FVRNotificationsDelegate XRInteractionProfileChangedDelegate;

public:
	UE_API void OnRegister() override;
	UE_API void OnUnregister() override;

private:
	/** Native handlers that get registered with the actual FCoreDelegates, and then proceed to broadcast to the delegates above */
	void HMDRecenteredDelegate_Handler()		{ HMDRecenteredDelegate.Broadcast(); }
	void HMDLostDelegate_Handler()				{ HMDLostDelegate.Broadcast(); }
	void HMDReconnectedDelegate_Handler()		{ HMDReconnectedDelegate.Broadcast(); }
	void HMDConnectCanceledDelegate_Handler()	{ HMDConnectCanceledDelegate.Broadcast(); }
	void HMDPutOnHeadDelegate_Handler()			{ HMDPutOnHeadDelegate.Broadcast(); }
	void HMDRemovedFromHeadDelegate_Handler()	{ HMDRemovedFromHeadDelegate.Broadcast(); }
	void VRControllerRecentered_Handler()		{ VRControllerRecenteredDelegate.Broadcast(); }
	void XRTrackingOriginChanged_Handler(const IXRTrackingSystem* TrackingSys)		{ XRTrackingOriginChangedDelegate.Broadcast(); }
	void XRPlayAreaChanged_Handler()			{ XRPlayAreaChangedDelegate.Broadcast(); }
	void XRInteractionProfileChanged_Handler()	{ XRInteractionProfileChangedDelegate.Broadcast(); }
};



#undef UE_API
