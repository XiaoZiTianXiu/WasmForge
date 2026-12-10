// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LiveLinkHubExportClient.h"

class FLiveLinkHubExportManager
{
public:

	FLiveLinkHubExportManager(FGuid InClientId,
							  FLiveLinkHubExportClient::FOnDataUploaded InDataUploaded,
							  uint64 InDefaultNumberOfWorkers = DefaultNumberOfWorkers);

	~FLiveLinkHubExportManager();

	[[nodiscard]] int32 ExportTake(const FLiveLinkHubExportClient::FTakeUploadParams& InTakeUploadParams,
								   const FString& InTakeDirectory,
								   const FTakeMetadata& InTakeMetadata);

	bool AbortExport(int32 InWorkerId);

	FGuid GetClientId() const;

private:

	static const uint64 DefaultNumberOfWorkers = 2;

	int32 GetPreferredWorkerIndex() const;

	FGuid ClientId;

	FCriticalSection Mutex;
	TArray<TSharedPtr<FLiveLinkHubExportClient>> Workers;
};
