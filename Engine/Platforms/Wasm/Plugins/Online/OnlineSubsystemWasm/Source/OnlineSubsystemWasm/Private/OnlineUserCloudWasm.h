// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Interfaces/OnlineUserCloudInterface.h"
#include "OnlineSubsystemWasmTypes.h"

class FOnlineSubsystemWasm;
class IHttpRequest;

/**
 * HTTPS REST (/v1/cloud/{userId}/{file}) user cloud storage with OPFS write-through local cache
 * (Saved/OnlineCloud/{userId}/) and ETag + SHA-256 conflict & integrity tracking.
 */
class FOnlineUserCloudWasm : public IOnlineUserCloud, public TSharedFromThis<FOnlineUserCloudWasm, ESPMode::ThreadSafe>
{
public:
	explicit FOnlineUserCloudWasm(FOnlineSubsystemWasm* InSubsystem);
	virtual ~FOnlineUserCloudWasm();

	// IOnlineUserCloud
	virtual bool GetFileContents(const FUniqueNetId& UserId, const FString& FileName, TArray<uint8>& FileContents) override;
	virtual bool ClearFiles(const FUniqueNetId& UserId) override;
	virtual bool ClearFile(const FUniqueNetId& UserId, const FString& FileName) override;
	virtual void EnumerateUserFiles(const FUniqueNetId& UserId) override;
	virtual void GetUserFileList(const FUniqueNetId& UserId, TArray<FCloudFileHeader>& UserFiles) override;
	virtual bool ReadUserFile(const FUniqueNetId& UserId, const FString& FileName) override;
	virtual bool WriteUserFile(const FUniqueNetId& UserId, const FString& FileName, TArray<uint8>& FileContents, bool bCompressBeforeUpload = false) override;
	virtual void CancelWriteUserFile(const FUniqueNetId& UserId, const FString& FileName) override;
	virtual bool DeleteUserFile(const FUniqueNetId& UserId, const FString& FileName, bool bShouldCloudDelete, bool bShouldLocallyDelete) override;
	virtual bool RequestUsageInfo(const FUniqueNetId& UserId) override;
	virtual void DumpCloudState(const FUniqueNetId& UserId) override;
	virtual void DumpCloudFileState(const FUniqueNetId& UserId, const FString& FileName) override;

private:
	FOnlineUserCloudWasm() = delete;

	struct FCachedCloudEntry
	{
		FCloudFile File;
		FString ETag;
		FString Sha256Hex;
	};

	struct FUserCloudBucket
	{
		TArray<FCloudFileHeader> Headers;
		TMap<FString, FCachedCloudEntry> Entries;
		TMap<FString, TSharedPtr<IHttpRequest, ESPMode::ThreadSafe>> ActiveWrites;
	};

	FString GetUserCacheDir(const FUniqueNetId& UserId) const;
	FString ResolveUserCloudRestUrl(const FUniqueNetId& UserId, const FString& SanitizedFileName = FString()) const;
	bool LoadFromOpfsCache(const FUniqueNetId& UserId, const FString& SanitizedFileName, TArray<uint8>& OutData, FString& OutETag, FString& OutSha256) const;
	bool SaveToOpfsCache(const FUniqueNetId& UserId, const FString& SanitizedFileName, const TArray<uint8>& Data, const FString& ETag, const FString& Sha256) const;
	bool DeleteFromOpfsCache(const FUniqueNetId& UserId, const FString& SanitizedFileName) const;
	void EnumerateOpfsCacheHeaders(const FUniqueNetId& UserId, TArray<FCloudFileHeader>& OutHeaders) const;

	FOnlineSubsystemWasm* WasmSubsystem;
	TMap<FString, FUserCloudBucket> UserBuckets;
};
