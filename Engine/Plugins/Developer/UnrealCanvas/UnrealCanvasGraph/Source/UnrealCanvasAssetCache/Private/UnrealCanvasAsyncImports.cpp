// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasAsyncImports.h"

#include "AssetImportTask.h"
#include "Editor.h"
#include "UObject/WeakObjectPtr.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasAsyncImports, Log, All);

namespace UE::UnrealCanvasBridge::Import
{
	static TArray<TWeakObjectPtr<UAssetImportTask>> GTrackedImports;
	static FDelegateHandle GEditorPreExitHandle;

	static void ForgetFinishedImports()
	{
		GTrackedImports.RemoveAll([](const TWeakObjectPtr<UAssetImportTask>& Task)
		{
			return !Task.IsValid() || Task->IsAsyncImportComplete();
		});
	}

	/** Runs before UEngine::PreExit, while the editor subsystems still exist. GetObjects waits
	 *  for an import that has started, running Interchange's game-thread work meanwhile, and an
	 *  import Interchange queued starts when a running one ends. One queued behind an import
	 *  nobody tracks may not start while this waits, so stop once a pass finishes nothing. */
	static void WaitForTrackedImports()
	{
		FEditorDelegates::OnEditorPreExit.Remove(GEditorPreExitHandle);
		GEditorPreExitHandle.Reset();

		ForgetFinishedImports();
		if (!GTrackedImports.IsEmpty())
		{
			UE_LOGF(LogUnrealCanvasAsyncImports, Log, "[UnrealCanvasImport] Waiting for %d import(s) before the editor exits.", GTrackedImports.Num());
		}
		int32 NumBeforePass = INDEX_NONE;
		while (!GTrackedImports.IsEmpty() && GTrackedImports.Num() != NumBeforePass)
		{
			NumBeforePass = GTrackedImports.Num();
			const TArray<TWeakObjectPtr<UAssetImportTask>> Pass = GTrackedImports;
			for (const TWeakObjectPtr<UAssetImportTask>& Task : Pass)
			{
				if (Task.IsValid())
				{
					Task->GetObjects();
				}
			}
			ForgetFinishedImports();
		}
		if (!GTrackedImports.IsEmpty())
		{
			UE_LOGF(LogUnrealCanvasAsyncImports, Warning, "[UnrealCanvasImport] %d import(s) still queued behind other imports as the editor exits.", GTrackedImports.Num());
		}
		GTrackedImports.Empty();
	}

	void TrackAsyncImport(UAssetImportTask* Task)
	{
		check(IsInGameThread());
		if (!GEditorPreExitHandle.IsValid())
		{
			GEditorPreExitHandle = FEditorDelegates::OnEditorPreExit.AddStatic(&WaitForTrackedImports);
		}
		ForgetFinishedImports();
		GTrackedImports.Add(Task);
	}
}
