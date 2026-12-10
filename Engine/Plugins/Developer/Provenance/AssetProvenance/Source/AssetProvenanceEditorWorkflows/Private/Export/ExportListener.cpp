// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Export/ExportListener.h"

#include "AssetExportTask.h"
#include "Export/Data/ExportedAsset.h"
#include "Exporters/Exporter.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

namespace UE::AssetProvenanceEditorWorkflows
{
FExportListener::FExportListener()
{
	UExporter::OnPreAssetExportTask.AddRaw(this, &FExportListener::OnPreAssetExportTask);
	UExporter::OnPostAssetExportTask.AddRaw(this, &FExportListener::OnPostAssetExportTask);
}

FExportListener::~FExportListener()
{
	UExporter::OnPreAssetExportTask.RemoveAll(this);
	UExporter::OnPostAssetExportTask.RemoveAll(this);
}

void FExportListener::OnPreAssetExportTask(const UAssetExportTask& InTask)
{
	// MinValue when the file does not exist yet.
	const FDateTime TimeStamp = IFileManager::Get().GetTimeStamp(*InTask.Filename);
	PendingExports.Add(FPendingExport{ .Task = &InTask, .Filename = InTask.Filename, .TimeStampBeforeExport = TimeStamp });
}

void FExportListener::OnPostAssetExportTask(const UAssetExportTask& InTask, bool bInSuccess)
{
	if (PendingExports.IsEmpty() || PendingExports.Last().Task != &InTask)
	{
		return;
	}

	const FPendingExport PendingExport = PendingExports.Pop();

	// A task can succeed without writing its file, e.g. when the exporter was cancelled or the file was already identical.
	const FDateTime TimeStamp = IFileManager::Get().GetTimeStamp(*PendingExport.Filename);
	const bool bWroteFile = bInSuccess && TimeStamp != FDateTime::MinValue() && TimeStamp != PendingExport.TimeStampBeforeExport;
	if (!bWroteFile)
	{
		return;
	}

	// Scripted exports may leave the exporter to the engine, which picks it by the file's extension.
	UObject* const Object = InTask.Object.Get();
	const FString Extension = FPaths::GetExtension(PendingExport.Filename);
	UExporter* const Exporter = InTask.Exporter ? InTask.Exporter.Get() : UExporter::FindExporter(Object, *Extension);

	const FExportedAsset ExportedAsset{ .Object = Object, .Exporter = Exporter, .Filename = PendingExport.Filename, .bAutomated = InTask.bAutomated };
	OnAssetExportedDelegate.Broadcast(ExportedAsset);
}
}
