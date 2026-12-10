// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ExportClient/ExportClient.h"

#include "Containers/Map.h"

#define UE_API CAPTUREMANAGERCPSCLIENT_API

namespace UE::CaptureManager {

class FCPSDataStream : public UE::CaptureManager::FBaseStream
{
public:
	using FData = TArray<uint8>;
	using FResults = TMap<FString, TMap<FString, UE::CaptureManager::TProtocolResult<FData>>>;

	DECLARE_DELEGATE_OneParam(FFileExportFinished, FResults InExportResults);

	UE_API FCPSDataStream(FFileExportFinished InFileExportFinished);
	UE_API ~FCPSDataStream();

	UE_API TProtocolResult<void> StartFile(const FString& InTakeName, const FString& InFileName) override;
	UE_API TProtocolResult<void> ProcessData(const FString& InTakeName, const FString& InFileName, const TConstArrayView<uint8>& InData) override;
	UE_API TProtocolResult<void> FinishFile(const FString& InTakeName, const FString& InFileName, const TStaticArray<uint8, 16>& InHash) override;

	UE_API void Finalize(UE::CaptureManager::TProtocolResult<void> InResult) override;

private:
	FData Data;
	FFileExportFinished FileExportFinished;

	FResults ExportResults;
};

}

#undef UE_API
