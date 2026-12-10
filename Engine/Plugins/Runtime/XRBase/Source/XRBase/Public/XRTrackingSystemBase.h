// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IXRTrackingSystem.h"
#include "IXRCamera.h"
#include "ARSupportInterface.h"

#define UE_API XRBASE_API

class FXRTrackingSystemDelegates
{
public:
	DECLARE_MULTICAST_DELEGATE_OneParam(FXRTrackingOriginChanged, const IXRTrackingSystem* /*TrackingSystem*/);
	static UE_API FXRTrackingOriginChanged OnXRTrackingOriginChanged;

	DECLARE_MULTICAST_DELEGATE(FXRPlayAreaChanged);
	static UE_API FXRPlayAreaChanged OnXRPlayAreaChanged;

	DECLARE_MULTICAST_DELEGATE(FXRInteractionProfileChanged);
	static UE_API FXRInteractionProfileChanged OnXRInteractionProfileChanged;
};

/** 
 * Base utility class for implementations of the IXRTrackingSystem interface
 * Contains helpers and default implementation of most abstract methods, so final implementations only need to override features that they support.
 */
class FXRTrackingSystemBase : public IXRTrackingSystem
{
public:
	UE_API FXRTrackingSystemBase(IARSystemSupport* InARImplementation);
	UE_API virtual ~FXRTrackingSystemBase();

	/**
	 * Whether or not the system supports positional tracking (either via sensor or other means).
	 * The default implementation always returns false, indicating that only rotational tracking is supported.
	 */
	virtual bool DoesSupportPositionalTracking() const override { return false; }

	/**
	 * If the system currently has valid tracking positions. If not supported at all, returns false.
	 * Defaults to calling DoesSupportPositionalTracking();
	 */
	virtual bool HasValidTrackingPosition() override { return DoesSupportPositionalTracking(); }

	/**
	 * Get the count of tracked devices.
	 *
	 * @param Type Optionally limit the count to a certain type
	 * @return the count of matching tracked devices.
	 *
	 * The default implementation calls EnumerateTrackedDevices and returns the number of elements added to the array.
	 */
	UE_API virtual uint32 CountTrackedDevices(EXRTrackedDeviceType Type = EXRTrackedDeviceType::Any) override;

	/**
	 * Check current tracking status of a device.
	 * @param DeviceId the device to request status for.
	 * @return true if the system currently has valid tracking info for the given device ID.
	 *
	 * The default implementation returns the result of calling GetCurrentPose(DeviceId, ...), ignoring the returned pose.
	 */
	UE_API virtual bool IsTracking(int32 DeviceId) override;

	/**
	 * If the device id represents a tracking sensor, reports the frustum properties in game-world space of the sensor.
	 * @param DeviceId the device to request information for.
	 * @param OutOrientation The current orientation of the device.
	 * @param OutPosition The current position of the device.
	 * @param OutSensorProperties A struct containing the tracking sensor properties.
	 * @return true if the device tracking is valid and supports returning tracking sensor properties.
	 *
	 * The default implementation returns false for all device ids.
	 */
	virtual bool GetTrackingSensorProperties(int32 DeviceId, FQuat& OutOrientation, FVector& OutPosition, FXRSensorProperties& OutSensorProperties) override
	{
		return false;
	}

	/**
	 * If the device id represents a tracking sensor, reports the device type.
	 * @param DeviceId the device to request information for.
	 * @return the device type enum.
	 */
	virtual EXRTrackedDeviceType GetTrackedDeviceType(int32 DeviceId) const override
	{
		return EXRTrackedDeviceType::Invalid;
	}

	/**
	 * If the device id represents a tracking sensor, reports the serial number as a string if the device supports it.
	 * @param DeviceId the device to request information for.
	 * @return the serial number of the device if it's available.
	 */
	virtual FString GetTrackedDevicePropertySerialNumber(int32 DeviceId) override
	{
		return FString(TEXT("NoSerial"));
	}

	/**
	 * Get the IXCamera instance for the given device.
	 * @param DeviceId the device the camera should track.
	 * @return a shared pointer to an IXRCamera.
	 *
	 * The default implementation only supports a single IXRCamera for the HMD Device, returning a FDefaultXRCamera instance.
	 */
	UE_API virtual TSharedPtr< class IXRCamera, ESPMode::ThreadSafe > GetXRCamera(int32 DeviceId = HMDDeviceId) override;

	/**
	 * Returns version string.
	 */
	virtual FString GetVersionString() const { return FString(TEXT("GenericHMD")); }

	UE_API virtual bool GetRelativeEyePose(int32 DeviceId, int32 ViewIndex, FQuat& OutOrientation, FVector& OutPosition) override;

	/**
	 * Sets tracking origin (either Local, LocalFloor, or Stage.  CustomOpenXR origins are handled automatically, View tracking origins are not allowed.).
	 *
	 * The default implementations simply ignores the origin value.
	 */
	virtual void SetTrackingOrigin(EHMDTrackingOrigin::Type NewOrigin) override { }

	/**
	 * Returns current tracking origin.
	 *
	 * The default implementation always reports 'local'-level tracking.
	 */
	virtual EHMDTrackingOrigin::Type GetTrackingOrigin() const override
	{
		return EHMDTrackingOrigin::Local;
	}

	/**
	 * Returns the system's latest known tracking-to-world transform.
	 */
	UE_API virtual FTransform GetTrackingToWorldTransform() const override;

	/** 
	 * Returns a transform for converting from 'Floor' origin space to 'Eye' origin space.
	 * The default implementation always returns the identity.
	 */
	virtual bool GetFloorToEyeTrackingTransform(FTransform& OutFloorToEye) const override { OutFloorToEye = FTransform::Identity; return false; }

	/**
	 * Refreshes the system's known tracking-to-world transform.
	 */
	UE_API virtual void UpdateTrackingToWorldTransform(const FTransform& TrackingToWorldOverride) override;

	/**
	 * Called to calibrate the offset transform between an external tracking source and the internal tracking source
	 * (e.g. mocap tracker to and HMD tracker).  This should be called once per session, or when the physical relationship
	 * between the external tracker and internal tracker changes (e.g. it was bumped or reattached).  After calibration,
	 * calling UpdateExternalTrackingPosition will try to correct the internal tracker to the calibrated offset to prevent
	 * drift between the two systems
	 *
	 * @param ExternalTrackingTransform		The transform in world-coordinates, of the reference marker of the external tracking system
	 */
	UE_API virtual void CalibrateExternalTrackingSource(const FTransform& ExternalTrackingTransform) override;

	/**
	* Called after calibration to attempt to pull the internal tracker (e.g. HMD tracking) in line with the external tracker
	* (e.g. mocap tracker).  This will set the internal tracker's base offset and rotation to match and realign the two systems.
	* This can be called every tick, or whenever realignment is desired.  Note that this may cause choppy movement if the two
	* systems diverge relative to each other, or a big jump if called infrequently when there has been significant drift
	*
	* @param ExternalTrackingTransform		The transform in world-coordinates, of the reference marker of the external tracking system
	*/
	UE_API virtual void UpdateExternalTrackingPosition(const FTransform& ExternalTrackingTransform) override;
	UE_API virtual class IXRLoadingScreen* GetLoadingScreen() override final;

	UE_API virtual void GetMotionControllerState(UObject* WorldContext, const EXRSpaceType XRSpaceType, const EControllerHand Hand, const EXRControllerPoseType XRControllerPoseType, FXRMotionControllerState& MotionControllerState) override;
	UE_API virtual void GetHandTrackingState(UObject* WorldContext, const EXRSpaceType XRSpaceType, const EControllerHand Hand, FXRHandTrackingState& HandTrackingState) override;
	UE_API virtual bool GetCurrentInteractionProfile(const EControllerHand Hand, FString& InteractionProfile) override;

	UE_API TSharedPtr<FARSupportInterface , ESPMode::ThreadSafe> GetARCompositionComponent() override;
	UE_API const TSharedPtr<const FARSupportInterface , ESPMode::ThreadSafe> GetARCompositionComponent() const override;

protected:

	/** Override this method if you need to customize the IXRLoadingScreen implementation.
	 *  It will be called from GetLoadingScreen() if LoadingScreen is not valid */
	UE_API virtual class IXRLoadingScreen* CreateLoadingScreen();

	/** 
	 * Meant to be called by sub-classes whenever the tracking origin is altered.
	 */
	virtual void OnTrackingOriginChanged()
	{
		FXRTrackingSystemDelegates::OnXRTrackingOriginChanged.Broadcast(this);
	}

	virtual void OnPlayAreaChanged()
	{
		FXRTrackingSystemDelegates::OnXRPlayAreaChanged.Broadcast();
	}

	/**
	 * Meant to be called by sub-classes whenever the interaction profile is altered.
	 */
	virtual void OnInteractionProfileChanged()
	{
		FXRTrackingSystemDelegates::OnXRInteractionProfileChanged.Broadcast();
	}

	/**
	 * Computes the project's tracking-to-world transform based off how the user 
	 * has set up their camera system (assumes the camera is parented to the XR 
	 * origin, and in turn uses that transform).
	 *
	 * Intended to be called from OnStartGameFrame()
	 */
	UE_API FTransform RefreshTrackingToWorldTransform(FWorldContext& WorldContext);
	UE_API FTransform ComputeTrackingToWorldTransform(FWorldContext& WorldContext) const;
	
	TSharedPtr< class FDefaultXRCamera, ESPMode::ThreadSafe > XRCamera;

	FTransform CachedTrackingToWorld;

	/**
	 * If the tracker is trying to lock itself to an external tracking source for drift control,
	 * this stores the calibrated offset between the external tracking system and the internal tracking system
	 * (e.g. a location from a mocap system tracker to the HMD's internal IMU).  UpdateExternalTrackingPostion
	 * will attempt to normalize the internal tracking system to match this calibration when called.
	 */
	FTransform CalibratedOffset;
	mutable class IXRLoadingScreen* LoadingScreen;

private:
	TSharedPtr<FARSupportInterface , ESPMode::ThreadSafe> ARCompositionComponent;
};

#undef UE_API
