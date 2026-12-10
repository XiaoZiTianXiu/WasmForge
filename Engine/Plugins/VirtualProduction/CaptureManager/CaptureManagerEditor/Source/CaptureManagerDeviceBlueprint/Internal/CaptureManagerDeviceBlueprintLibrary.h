// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "CaptureManagerDeviceSession.h"
#include "CaptureManagerDeviceTypes.h"
#include "CaptureManagerDeviceDiscoverAsyncResult.h"
#include "CaptureManagerDeviceListTakesAsyncResult.h"
#include "CaptureManagerDeviceDownloadAsyncResult.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "CaptureManagerDeviceBlueprintLibrary.generated.h"

#define UE_API CAPTUREMANAGERDEVICEBLUEPRINT_API

DECLARE_DYNAMIC_DELEGATE_OneParam(FCaptureManagerDeviceConnected, UCaptureManagerDeviceSession*, Session);
DECLARE_DYNAMIC_DELEGATE_ThreeParams(FCaptureManagerDeviceConnectFailed, FString, DeviceName, ECaptureManagerDeviceError, ErrorCode, FText, ErrorMessage);
DECLARE_DYNAMIC_DELEGATE_TwoParams(FCaptureManagerDeviceGetTakesResult, UCaptureManagerDeviceSession*, Session, const TArray<FCaptureManagerDeviceTakeInfo>&, Takes);
DECLARE_DYNAMIC_DELEGATE_ThreeParams(FCaptureManagerDeviceGetTakesFailed, UCaptureManagerDeviceSession*, Session, ECaptureManagerDeviceError, ErrorCode, FText, ErrorMessage);
DECLARE_DYNAMIC_DELEGATE_ThreeParams(FCaptureManagerDeviceDownloadResult, UCaptureManagerDeviceSession*, Session, FString, TakeName, FString, TakeDirectoryPath);
DECLARE_DYNAMIC_DELEGATE_FourParams(FCaptureManagerDeviceDownloadFailed, UCaptureManagerDeviceSession*, Session, FString, TakeName, ECaptureManagerDeviceError, ErrorCode, FText, ErrorMessage);
DECLARE_DYNAMIC_DELEGATE_ThreeParams(FCaptureManagerDeviceDownloadProgress, UCaptureManagerDeviceSession*, Session, FString, TakeName, float, Progress);
DECLARE_DYNAMIC_DELEGATE(FCaptureManagerDeviceDisconnected);

UCLASS(MinimalAPI)
class UCaptureManagerDeviceBlueprintLibrary : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()

public:

	// ---------------------------------------------------------------------------
	// AI / Python callable operations
	// ---------------------------------------------------------------------------

	/**
	 * Finds capture devices (e.g. Live Link Face) on the local network. Sends a discovery request and listens
	 * for replies. Pass a returned IpAddress and Port as the Endpoint of ListDeviceTakes or DownloadDeviceTakes.
	 * A device that is off, on another network, or behind a firewall does not reply, so an empty Devices list is
	 * not an error. If an expected device is missing, ask the user for its IP address and call ListDeviceTakes.
	 * Read-only.
	 *
	 * @param ListenTimeoutSeconds  Seconds to listen for replies. Default: 3. Clamped to 1..10.
	 * @param MaxResults            Maximum devices to return; 0 = no limit. Default: 0. Negative counts as 0.
	 * @return Devices that replied, each listed once. Error: [ConnectionFailed] = listening could not start; ask the
	 *   user for the device's IP address instead. [Canceled] = canceled, do not retry unless asked.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "CaptureManager|Device")
	static UE_API UCaptureManagerDeviceDiscoverAsyncResult* DiscoverDevices(UPARAM(meta = (ClampMin = "1", ClampMax = "10")) int32 ListenTimeoutSeconds = 3, int32 MaxResults = 0);

	/**
	 * Lists the takes stored on one capture device. Connects, reads the take list, and disconnects; pass each
	 * TakeName to DownloadDeviceTakes. Takes are sorted by TakeName (case-sensitive). Separate calls are not an
	 * isolated snapshot if device contents change. Read-only.
	 *
	 * @param Endpoint    Device address from DiscoverDevices or the user.
	 * @param MaxResults  Maximum takes to return; 0 = no limit. Default: 10. Negative counts as 0.
	 * @param Offset      Number of takes to skip. Default: 0. Negative counts as 0.
	 * @return The takes. Check bTruncated; if true, more takes remain, call again with Offset = Offset + Takes.Num().
	 *   Error: [InvalidArgument] = fix IpAddress or Port; [ConnectionFailed] or [ConnectionTimeout] = check the
	 *   device is on, on the same network, and its capture app is open, then retry; [Disconnected] = the device
	 *   dropped the connection, retry; [Canceled] = canceled, do not retry unless asked.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "CaptureManager|Device")
	static UE_API UCaptureManagerDeviceListTakesAsyncResult* ListDeviceTakes(
		const FCaptureManagerDeviceEndpoint& Endpoint,
		UPARAM(meta = (ClampMin = "0")) int32 MaxResults = 10,
		UPARAM(meta = (ClampMin = "0")) int32 Offset = 0);

	/**
	 * Copies takes from a capture device (e.g. Live Link Face) into a local folder, one after another.
	 * Use TakeName values from ListDeviceTakes; pass each LocalTakeDirectory to StartLiveLinkFaceIngest.
	 *
	 * Existing folders are never touched: if <DownloadRootDirectory>/<TakeName> already exists,
	 * the take is SkippedExisting and the network download is skipped. To re-download, ask the user
	 * to delete or rename that folder first.
	 * Safe to retry with the same request: completed takes come back SkippedExisting.
	 *
	 * A failure in one take does not stop the others. A lost connection or cancellation stops the batch;
	 * takes not finished are Aborted. The editor shows a progress notification the user can cancel.
	 *
	 * @param Request  See FCaptureManagerBatchDownloadRequest.
	 * @return Error when the request was rejected or the device was not reached: [InvalidArgument] = invalid Endpoint,
	 *   empty TakeNames, empty or relative DownloadRootDirectory, or ConnectionTimeoutSeconds not positive, fix the
	 *   field named in the message; [ConnectionFailed], [ConnectionTimeout] or [Disconnected] = the device could not be
	 *   reached, check it is on and reachable, then retry the same request; [Canceled] = canceled before the device was
	 *   reached, do not retry unless the user asks. An Error carries no per-take results, even for takes whose folders
	 *   already existed; retrying the same request reports those as SkippedExisting. Otherwise TakeResults has one entry per requested name, in
	 *   order. Status: Succeeded = downloaded now; SkippedExisting = folder already existed, contents not checked;
	 *   Failed = this take failed (InvalidArgument: unsafe/duplicate name or session/device rejected the arguments; TakeNotFound: re-run
	 *   ListDeviceTakes; DownloadFailed: retry once, then report); Aborted = not finished because the batch stopped.
	 *   ErrorCode: PartialFailure = one or more takes, possibly all, failed or were aborted, see each take; Disconnected = the device dropped the
	 *   connection, retry the same request; Canceled = user or device canceled, do not retry unless the user asks.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "CaptureManager|Device")
	static UE_API UCaptureManagerDeviceDownloadAsyncResult* DownloadDeviceTakes(const FCaptureManagerBatchDownloadRequest& Request);

	/**
	 * Connect to a device (e.g. LiveLink Face on iPhone/iPad) by IP address.
	 * Returns a session handle via OnSuccess, used by all subsequent device operations.
	 *
	 * Note: The device uses a second port for file transfers, reported during
	 * connection. If downloads fail while the connection succeeds, check that
	 * this port is also accessible through any firewalls.
	 *
	 * @param DeviceName      Optional display name for the device. Stored on the session for use in logging and error messages. Defaults to "IP:Port" if empty.
	 * @param IpAddress       IP address of the device.
	 * @param Port            Default is 14785.
	 * @param TimeoutSeconds  Maximum time to wait for connection.
	 * @param OnSuccess       Called on the game thread when connected.
	 * @param OnFailure       Called on the game thread if the connection fails or times out.
	 */
	UFUNCTION(BlueprintCallable, Category = "CaptureManager|Device",
		meta = (DisplayName = "Connect to Device",
			Keywords = "iphone ipad livelink",
			Port = "14785", TimeoutSeconds = "30"))
	static UE_API void ConnectToDevice(
		FString DeviceName,
		FString IpAddress,
		int32 Port,
		int32 TimeoutSeconds,
		FCaptureManagerDeviceConnected OnSuccess,
		FCaptureManagerDeviceConnectFailed OnFailure
	);

	/**
	 * Retrieve the list of takes available on a connected device.
	 *
	 * @param Session    Session handle from ConnectToDevice.
	 * @param OnSuccess  Called on the game thread when the fetch succeeds.
	 * @param OnFailure  Called on the game thread if the fetch fails.
	 */
	UFUNCTION(BlueprintCallable, Category = "CaptureManager|Device",
		meta = (DisplayName = "Get Device Takes",
			Keywords = "iphone ipad livelink fetch"))
	static UE_API void GetDeviceTakes(
		UCaptureManagerDeviceSession* Session,
		FCaptureManagerDeviceGetTakesResult OnSuccess,
		FCaptureManagerDeviceGetTakesFailed OnFailure
	);

	/**
	 * Download a take from a connected device to a local directory.
	 * The downloaded directory can be passed directly to Ingest Live Link Face.
	 *
	 * @param Session                Session handle from ConnectToDevice.
	 * @param TakeName               Name of the take to download (from GetDeviceTakes).
	 * @param DownloadRootDirectory  Local directory to download into. A subdirectory named after the take is created automatically. If the subdirectory already exists it is deleted first.
	 * @param OnSuccess              Called on the game thread when the download completes.
	 * @param OnFailure              Called on the game thread if the download fails.
	 * @param OnProgress             Called on the game thread with download progress (0.0 to 1.0).
	 */
	UFUNCTION(BlueprintCallable, Category = "CaptureManager|Device",
		meta = (DisplayName = "Download Device Take", Keywords = "iphone ipad livelink"))
	static UE_API void DownloadDeviceTake(
		UCaptureManagerDeviceSession* Session,
		FString TakeName,
		FString DownloadRootDirectory,
		FCaptureManagerDeviceDownloadResult OnSuccess,
		FCaptureManagerDeviceDownloadFailed OnFailure,
		FCaptureManagerDeviceDownloadProgress OnProgress
	);

	/**
	 * Cancel an in-flight download by take name.
	 * The download's OnFailure callback will fire with a cancellation error.
	 *
	 * @param Session       Session handle from ConnectToDevice.
	 * @param TakeName      Name of the take whose download to cancel.
	 * @param ErrorMessage  Populated on failure with a description of why cancellation failed.
	 * @return              True if a download for this take was found and cancellation was initiated, including a download
	 *                      that has not started transferring yet: it is canceled as soon as it starts. Repeating the
	 *                      request returns true and has no further effect. False if no active download exists for this take.
	 */
	UFUNCTION(BlueprintCallable, Category = "CaptureManager|Device",
		meta = (DisplayName = "Cancel Device Download", Keywords = "abort stop"))
	static UE_API bool CancelDeviceDownload(
		UCaptureManagerDeviceSession* Session,
		FString TakeName,
		FText& ErrorMessage);

	/**
	 * Disconnect from a device and release the session.
	 * Cancels any in-flight downloads. Safe to call with a null session.
	 *
	 * @param Session     Session handle to disconnect.
	 * @param OnComplete  Called on the game thread when the session is fully torn down.
	 */
	UFUNCTION(BlueprintCallable, Category = "CaptureManager|Device",
		meta = (DisplayName = "Disconnect Device", Keywords = "close"))
	static UE_API void DisconnectDevice(
		UCaptureManagerDeviceSession* Session,
		FCaptureManagerDeviceDisconnected OnComplete
	);

	/**
	 * Disconnect from a device, blocking until teardown is complete.
	 * Cancels any in-flight downloads. Safe to call with a null session.
	 *
	 * @param Session  Session handle to disconnect.
	 */
	UFUNCTION(BlueprintCallable, Category = "CaptureManager|Device|Blocking",
		meta = (DisplayName = "Disconnect Device", Keywords = "close"))
	static UE_API void DisconnectDeviceSync(UCaptureManagerDeviceSession* Session);

	/**
	 * Connect to a device and block until connected or timed out.
	 * Intended for Python scripts and other contexts where blocking is acceptable.
	 *
	 * @param DeviceName      Optional display name for the device. Defaults to "IP:Port" if empty.
	 * @param IpAddress       IP address of the device.
	 * @param Port            Default is 14785.
	 * @param TimeoutSeconds  Maximum time to wait for connection.
	 * @param ErrorCode       Error code on failure.
	 * @param ErrorMessage    Error description on failure.
	 * @return                Session handle on success, nullptr on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "CaptureManager|Device|Blocking",
		meta = (DisplayName = "Connect to Device",
			ReturnDisplayName = "Session",
			Keywords = "iphone ipad livelink",
			Port = "14785",
			TimeoutSeconds = "30"))
	static UE_API UCaptureManagerDeviceSession* ConnectToDeviceSync(
		const FString& DeviceName,
		const FString& IpAddress,
		int32 Port,
		int32 TimeoutSeconds,
		ECaptureManagerDeviceError& ErrorCode,
		FText& ErrorMessage
	);

	/**
	 * Retrieve the list of takes available on a connected device, blocking until complete.
	 *
	 * @param Session       Session handle from ConnectToDevice.
	 * @param ErrorCode     Error code on failure.
	 * @param ErrorMessage  Error description on failure.
	 * @return              Array of take info. Empty on failure or if no takes exist.
	 */
	UFUNCTION(BlueprintCallable, Category = "CaptureManager|Device|Blocking",
		meta = (DisplayName = "Get Device Takes",
			ReturnDisplayName = "Takes",
			Keywords = "iphone ipad livelink fetch"))
	static UE_API TArray<FCaptureManagerDeviceTakeInfo> GetDeviceTakesSync(
		UCaptureManagerDeviceSession* Session,
		ECaptureManagerDeviceError& ErrorCode,
		FText& ErrorMessage
	);

	/**
	 * Download a take from a connected device, blocking until complete.
	 * The returned directory can be passed directly to Ingest Live Link Face.
	 *
	 * @param Session                Session handle from ConnectToDevice.
	 * @param TakeName               Name of the take to download (from GetDeviceTakes).
	 * @param DownloadRootDirectory  Local directory to download into. A subdirectory named after the take is created automatically. If the subdirectory already exists it is deleted first.
	 * @param ErrorCode              Error code on failure.
	 * @param ErrorMessage           Error description on failure.
	 * @return                       Full path to the downloaded take directory. Empty on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "CaptureManager|Device|Blocking",
		meta = (DisplayName = "Download Device Take",
			ReturnDisplayName = "TakeDirectoryPath",
			Keywords = "iphone ipad livelink"))
	static UE_API FString DownloadDeviceTakeSync(
		UCaptureManagerDeviceSession* Session,
		const FString& TakeName,
		const FString& DownloadRootDirectory,
		ECaptureManagerDeviceError& ErrorCode,
		FText& ErrorMessage
	);
};

#undef UE_API
