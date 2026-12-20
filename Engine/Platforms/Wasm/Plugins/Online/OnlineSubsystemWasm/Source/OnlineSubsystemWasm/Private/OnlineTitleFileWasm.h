// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Interfaces/OnlineTitleFileInterface.h"
#include "OnlineSubsystemWasmTypes.h"

class FOnlineSubsystemWasm;

/**
 * HTTPS REST (/v1/titlefiles/{file}) title configuration & asset storage with OPFS write-through cache
 * (Saved/OnlineCloud/_TitleFiles/) and ETag / SHA-256 verification.
 */
class FOnlineTitleFileWasm : public IOnlineTitleFile, public TSharedFromThis<FOnlineTitleFileWasm, ESPMode::ThreadSafe>
{
public:
	explicit FOnlineTitleFileWasm(FOnlineSubsystemWasm* InSubsystem);
	virtual ~FOnlineTitleFileWasm() = default;

	// IOnlineTitleFile
	virtual bool GetFileContents(const FString& FileName, TArray<uint8>& FileContents) override;
	virtual bool ClearFiles() override;
	virtual bool ClearFile(const FString& FileName) override;
	virtual void DeleteCachedFiles(bool bSkipEnumerated) override;
	virtual bool EnumerateFiles(const FPagedQuery& Page = FPagedQuery()) override;
	virtual void GetFileList(TArray<FCloudFileHeader>& Files) override;
	virtual bool ReadFile(const FString& FileName) override;

private:
	FOnlineTitleFileWasm() = delete;

	struct FCachedTitleEntry
	{
		FCloudFile File;
		FString ETag;
		FString Sha256Hex;
	};

	FString GetTitleCacheDir() const;
	FString ResolveTitleFileRestUrl(const FString& SanitizedFileName = FString()) const;
	bool LoadFromOpfsCache(const FString& SanitizedFileName, TArray<uint8>& OutData, FString& OutETag, FString& OutSha256) const;
	bool SaveToOpfsCache(const FString& SanitizedFileName, const TArray<uint8>& Data, const FString& ETag, const FString& Sha256) const;
	void EnumerateOpfsTitleHeaders(TArray<FCloudFileHeader>& OutHeaders) const;

	FOnlineSubsystemWasm* WasmSubsystem;
	TArray<FCloudFileHeader> FileHeaders;
	TMap<FString, FCachedTitleEntry> CachedFiles;
};
