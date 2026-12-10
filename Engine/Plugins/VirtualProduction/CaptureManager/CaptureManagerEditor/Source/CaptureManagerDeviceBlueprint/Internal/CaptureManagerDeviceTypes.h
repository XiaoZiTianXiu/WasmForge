// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "CaptureManagerDeviceTypes.generated.h"

/** Why a device operation, or one take within it, did not succeed. */
UENUM(BlueprintType)
enum class ECaptureManagerDeviceToolError : uint8
{
	NoError,
	InvalidArgument,
	ConnectionFailed,
	ConnectionTimeout,
	Disconnected,
	TakeNotFound,
	DownloadFailed,
	Canceled,
	PartialFailure
};
//~ UENUM per-value docs do not ship; per-label meaning lives in the DownloadDeviceTakes @return text. The same names label
//~ the Error of a failed device call, e.g. "[ConnectionTimeout] ...".

/** Outcome of one requested take. */
UENUM(BlueprintType)
enum class ECaptureManagerTakeDownloadStatus : uint8
{
	Succeeded,
	SkippedExisting,
	Failed,
	Aborted
};

/** Device network address. REQUIRED: IpAddress must be set; do not pass {}. */
USTRUCT(BlueprintType)
struct FCaptureManagerDeviceEndpoint
{
	GENERATED_BODY()

	/** IPv4 address, e.g. "192.168.1.40". REQUIRED. */
	UPROPERTY(BlueprintReadWrite, Category = "CaptureManager|Device")
	FString IpAddress;

	/** Device control port. Default: 14785. Never pass 0. */
	UPROPERTY(BlueprintReadWrite, Category = "CaptureManager|Device")
	int32 Port = 14785;
};

/** One device that answered discovery. Output only. */
USTRUCT(BlueprintType)
struct FCaptureManagerDiscoveredDevice
{
	GENERATED_BODY()

	/** Name the device reports. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	FString DeviceName;

	/** IPv4 address to pass in Endpoint. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	FString IpAddress;

	/** Control port to pass in Endpoint. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	int32 Port = 14785;
};

/** One take stored on a device. Output only. */
USTRUCT(BlueprintType)
struct FCaptureManagerDeviceTakeMetadata
{
	GENERATED_BODY()

	/** Name to pass in TakeNames. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	FString TakeName;

	/** Slate name. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	FString Slate;

	/** Take number within the slate. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	int32 TakeNumber = 0;

	/** Recording time, ISO 8601; empty if the device sent an unparsable time. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	FString RecordedTimestamp;

	/** Total size of the take's files in bytes. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	int64 TotalSizeBytes = 0;
};

/** REQUIRED request: Endpoint.IpAddress, TakeNames and DownloadRootDirectory must be set; do not pass {}. */
USTRUCT(BlueprintType)
struct FCaptureManagerBatchDownloadRequest
{
	GENERATED_BODY()

	/** Device to download from. REQUIRED. */
	UPROPERTY(BlueprintReadWrite, Category = "CaptureManager|Device")
	FCaptureManagerDeviceEndpoint Endpoint;

	/** TakeName values from ListDeviceTakes, downloaded in this order. REQUIRED, non-empty. Names differing only by case count as duplicates. */
	UPROPERTY(BlueprintReadWrite, Category = "CaptureManager|Device")
	TArray<FString> TakeNames;

	/** Absolute local folder. Each take lands in <DownloadRootDirectory>/<TakeName>. Created if missing. REQUIRED. */
	UPROPERTY(BlueprintReadWrite, Category = "CaptureManager|Device")
	FString DownloadRootDirectory;

	/** Seconds to wait for the device to accept the connection. Default: 30. Never pass 0. */
	UPROPERTY(BlueprintReadWrite, Category = "CaptureManager|Device")
	int32 ConnectionTimeoutSeconds = 30;
};

/** Outcome for one requested take. Output only. */
USTRUCT(BlueprintType)
struct FCaptureManagerTakeDownloadResult
{
	GENERATED_BODY()

	/** Requested name, as given. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	FString TakeName;

	/** Outcome; see DownloadDeviceTakes @return. Default: Aborted. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	ECaptureManagerTakeDownloadStatus Status = ECaptureManagerTakeDownloadStatus::Aborted;

	/** Why, when Status is Failed or Aborted; NoError otherwise. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	ECaptureManagerDeviceToolError ErrorCode = ECaptureManagerDeviceToolError::NoError;

	/** Local take folder for Succeeded and SkippedExisting; empty otherwise. Pass to StartLiveLinkFaceIngest. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	FString LocalTakeDirectory;

	/** Recovery-oriented reason when Status is Failed. Empty when Status is Aborted (the batch ErrorCode and ErrorMessage explain why). */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	FString ErrorMessage;
};

/** Output only. */
USTRUCT(BlueprintType)
struct FCaptureManagerDiscoverDevicesResult
{
	GENERATED_BODY()

	/** Up to MaxResults devices. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	TArray<FCaptureManagerDiscoveredDevice> Devices;

	/** Devices that replied, counted once per IpAddress and Port, before MaxResults was applied. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	int32 TotalFound = 0;

	/** True when TotalFound exceeds the number of returned Devices. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	bool bTruncated = false;
};

/** Output only. */
USTRUCT(BlueprintType)
struct FCaptureManagerListDeviceTakesResult
{
	GENERATED_BODY()

	/** Up to MaxResults takes. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	TArray<FCaptureManagerDeviceTakeMetadata> Takes;

	/** Total number of takes on the device across all pages. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	int32 TotalTakesOnDevice = 0;

	/** True when more takes remain on the device after this page. Call again with Offset = Offset + Takes.Num() to continue. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	bool bTruncated = false;
};

/** Output only. Returned once the request was accepted, including Canceled, Disconnected and partial failure. */
USTRUCT(BlueprintType)
struct FCaptureManagerBatchDownloadTakesResult
{
	GENERATED_BODY()

	/** One per requested name, same order. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	TArray<FCaptureManagerTakeDownloadResult> TakeResults;

	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	int32 SucceededCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	int32 SkippedExistingCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	int32 FailedCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	int32 AbortedCount = 0;

	/** NoError, PartialFailure, Canceled or Disconnected. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	ECaptureManagerDeviceToolError ErrorCode = ECaptureManagerDeviceToolError::NoError;

	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Device")
	FString ErrorMessage;
};
