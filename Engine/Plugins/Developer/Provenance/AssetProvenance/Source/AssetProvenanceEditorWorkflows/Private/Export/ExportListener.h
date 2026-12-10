// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "Misc/DateTime.h"
#include "Templates/UnrealTemplate.h"

class UAssetExportTask;

namespace UE::AssetProvenanceEditorWorkflows
{
struct FExportedAsset;

/** Reports every file an export task writes, along with the asset it was exported from. */
class FExportListener : public FNoncopyable
{
public:

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnAssetExported, const FExportedAsset& /*ExportedAsset*/);

	FExportListener();
	~FExportListener();

	/** Broadcast when an export task wrote its file. Not broadcast for tasks that wrote nothing, e.g. a cancelled export. */
	FOnAssetExported& OnAssetExported() { return OnAssetExportedDelegate; }

private:

	/** The target file as it was before an export task ran, to tell whether the task wrote it. */
	struct FPendingExport
	{
		const UAssetExportTask* Task = nullptr;
		FString Filename;
		FDateTime TimeStampBeforeExport;
	};

	/** A stack, because an exporter may run export tasks of its own. */
	TArray<FPendingExport> PendingExports;

	FOnAssetExported OnAssetExportedDelegate;

	void OnPreAssetExportTask(const UAssetExportTask& InTask);
	void OnPostAssetExportTask(const UAssetExportTask& InTask, bool bInSuccess);
};
}
