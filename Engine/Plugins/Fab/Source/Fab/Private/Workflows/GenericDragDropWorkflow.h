// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GenericImportWorkflow.h"

#include "Utilities/DragImportOperation.h"

class FGenericDragDropWorkflow : public FGenericImportWorkflow
{
public:
	FGenericDragDropWorkflow(const FString& InAssetId, const FString& InAssetName);

	virtual void Execute() override;

	virtual void OnContentDownloadProgress(const FFabDownloadRequest* Request, const FFabDownloadStats& DownloadStats) override;

	virtual void CompleteWorkflow() override;
	virtual void CancelWorkflow() override;

private:
	bool CheckForCachedAsset(const FString& SearchPath, FAssetData& CachedMeshData) const;

private:
	FDelegateHandle SignedUrlHandle;

	TUniquePtr<FDragImportOperation> DragOperation;
};
