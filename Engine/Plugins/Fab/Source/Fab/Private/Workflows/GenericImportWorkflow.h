// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "FabDownloader.h"
#include "NotificationProgressWidget.h"

#include "AssetRegistry/AssetData.h"

#include "Workflows/FabWorkflow.h"

class FGenericImportWorkflow : public IFabWorkflow
{
public:
	FGenericImportWorkflow(const FString& InAssetId, const FString& InAssetName, const FString& InDownloadURL);

	virtual void Execute() override;

protected:
	virtual void ImportContent(const TArray<FString>& SourceFiles) override;
	virtual void DownloadContent() override;

	virtual void OnContentDownloadProgress(const FFabDownloadRequest* Request, const FFabDownloadStats& DownloadStats) override;
	virtual void OnContentDownloadComplete(const FFabDownloadRequest* Request, const FFabDownloadStats& DownloadStats) override;

	virtual void CompleteWorkflow() override;

protected:
	bool bIsDragDropWorkflow = false;

	TSharedPtr<FFabDownloadRequest> DownloadRequest;
};
