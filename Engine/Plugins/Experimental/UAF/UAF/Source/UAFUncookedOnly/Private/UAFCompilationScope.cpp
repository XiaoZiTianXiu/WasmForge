// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFCompilationScope.h"

#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "Editor.h"
#include "StatusBarSubsystem.h"
#include "UncookedOnlyUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Logging/MessageLog.h"
#include "Misc/UObjectToken.h"

#define LOCTEXT_NAMESPACE "UAFCompilationScope"

namespace UE::UAF::UncookedOnly
{

struct FCompileJobThreadData
{
	FText JobName;
	TMap<TWeakObjectPtr<const UObject>, FCompilerResultsLog> PerObjectCompileLog;
	TArray<TWeakObjectPtr<UUAFRigVMAsset>> CompiledAssets;
	int32 ScopeDepth = 0;
	double StartTimeInSeconds = 0;
};

static FCompileJobThreadData& GetCompileJobData()
{
	static thread_local FCompileJobThreadData GCompileJobData;
	return GCompileJobData;
}

Compilation::FOnCompileJobBatchEvent& Compilation::OnCompileJobBatchFinished()
{
	static FOnCompileJobBatchEvent OnCompileJobBatchFinished;
	return OnCompileJobBatchFinished;
}

void Compilation::RequestAssetCompilation(UUAFRigVMAsset* InAsset)
{
	FCompilationScope Scope(InAsset);
	UUAFRigVMAssetEditorData* EditorData = FUtils::GetEditorData<UUAFRigVMAssetEditorData>(InAsset);
	EditorData->RequestVMRecompilation();
}

void Compilation::RequestAssetCompilation(TConstArrayView<UUAFRigVMAsset*> InAssets)
{
	if (InAssets.Num())
	{
		FCompilationScope Scope(InAssets);

		for (UUAFRigVMAsset* Asset : InAssets)
		{
			check(Asset);
			UUAFRigVMAssetEditorData* EditorData = FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
			EditorData->RequestVMRecompilation();
		}
	}
}

FCompilationScope::FCompilationScope(const FText& InJobName)
	: FCompilationScope(InJobName, TConstArrayView<UUAFRigVMAsset*>())
{
}

FCompilationScope::FCompilationScope(UUAFRigVMAsset* InAsset)
	: FCompilationScope(FText::Format(LOCTEXT("AssetCompilationFormat", "Compiling {0}"), FText::FromName(InAsset->GetFName())), InAsset)
{
}

FCompilationScope::FCompilationScope(TConstArrayView<UUAFRigVMAsset*> InAssets)
{
	FString AssetsList;	
	for (const UUAFRigVMAsset* Asset : InAssets)
	{
		if (AssetsList.Len())
		{
			AssetsList.Append(TEXT(", "));
		}
		
		AssetsList.Append(Asset->GetName());
	}
	
	ProcessAssets(FText::Format(LOCTEXT("MultiAssetCompilationFormat", "Compiling ({0})"), FText::FromString(AssetsList)), InAssets);
}

FCompilationScope::FCompilationScope(const FText& InJobName, UUAFRigVMAsset* InAsset)
	: FCompilationScope(InJobName, {&InAsset, 1})
{
	check(InAsset);
}

FCompilationScope::FCompilationScope(const FText& InJobName, TConstArrayView<UUAFRigVMAsset*> InAssets)
{
	ProcessAssets(InJobName, InAssets);
}

FCompilationScope::~FCompilationScope()
{
	FCompileJobThreadData* ThreadData = &GetCompileJobData();

	if(ThreadData->ScopeDepth == 1)
	{
		if(ThreadData->CompiledAssets.Num())
		{
			TMap<const UUAFRigVMAsset*, double> AssetCompileSeconds;
			for (TWeakObjectPtr<UUAFRigVMAsset> WeakAsset : ThreadData->CompiledAssets)
			{
				if (UUAFRigVMAsset* Asset = WeakAsset.Get())
				{
					UUAFRigVMAssetEditorData* EditorData = FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
					if(EditorData != nullptr && !EditorData->bSuspendCompilationNotifications)
					{
						const double CompileStartSeconds = FPlatformTime::Seconds();
						EditorData->DecrementVMRecompileBracket();
						AssetCompileSeconds.Add(Asset, FPlatformTime::Seconds() - CompileStartSeconds);
					}
				}
			}

			// Broadcast compilation finished so reallocation can occur
			TArray<Compilation::FCompileJobResult> FinishedResults;
			FinishedResults.Reserve(ThreadData->CompiledAssets.Num());
			for (TWeakObjectPtr<UUAFRigVMAsset> WeakAsset : ThreadData->CompiledAssets)
			{
				UUAFRigVMAsset* Asset = WeakAsset.Get();
				if (Asset == nullptr)
				{
					continue;
				}

				UUAFRigVMAssetEditorData* EditorData = FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
				if (EditorData == nullptr)
				{
					continue;
				}

				Asset->CompilationState = [&EditorData]()
				{
					if (EditorData->bErrorsDuringCompilation)
					{
						return EAnimNextRigVMAssetState::CompiledWithErrors;
					}

					if (EditorData->bWarningsDuringCompilation)
					{
						return EAnimNextRigVMAssetState::CompiledWithWarnings;
					}

					return EAnimNextRigVMAssetState::CompiledWithSuccess;
				}();

				// Store compilation messages, transiently, on asset its editor-data. This allows for retrieving them after compiler-tab/listing is recreated.
				if (const FCompilerResultsLog* AssetCompileLog = ThreadData->PerObjectCompileLog.Find(Asset))
				{
					EditorData->LastCompileMessages = AssetCompileLog->Messages;
				}
				else
				{
					EditorData->LastCompileMessages.Reset();
				}

				if (!EditorData->bSuspendCompilationNotifications)
				{
					UUAFRigVMAsset::OnCompileJobFinished().Broadcast(Asset);
					EditorData->OnCompileJobFinished();
					FinishedResults.Add({ Asset, AssetCompileSeconds.FindRef(Asset) });
				}
			}

			if (FinishedResults.Num() > 0)
			{
				Compilation::OnCompileJobBatchFinished().Broadcast(FinishedResults);
			}
		}

		ThreadData->CompiledAssets.Empty();

		ThreadData->PerObjectCompileLog.Reset();
		ThreadData->JobName = FText::GetEmpty();
		ThreadData->StartTimeInSeconds = 0.0;
	}

	--ThreadData->ScopeDepth;
}

FCompilerResultsLog& FCompilationScope::GetLogForObject(const UObject* InObject)
{
	check(InObject);

	FCompileJobThreadData* ThreadData = &GetCompileJobData();
	if (FCompilerResultsLog* ExistingLog = ThreadData->PerObjectCompileLog.Find(InObject))
	{
		return *ExistingLog;
	}

	// Without a source path, messages echoed to the output log (e.g. during a cook) do not say which asset they came from
	FCompilerResultsLog& NewLog = ThreadData->PerObjectCompileLog.Add(InObject);
	NewLog.SetSourcePath(InObject->GetPathName());
	return NewLog;
}

void FCompilationScope::ProcessAssets(const FText& InJobName, TConstArrayView<UUAFRigVMAsset*> InAssets)
{
	FCompileJobThreadData* ThreadData = &GetCompileJobData();
	
	if (ThreadData->ScopeDepth == 0)
	{
		ThreadData->JobName = InJobName;
		ThreadData->StartTimeInSeconds = FPlatformTime::Seconds();
	}
		
	++ThreadData->ScopeDepth;

	for(UUAFRigVMAsset* Asset : InAssets)
	{
		check(Asset);
		UUAFRigVMAssetEditorData* EditorData = FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
		if(EditorData == nullptr)
		{
			continue;
		}

		if (!ThreadData->CompiledAssets.Contains(Asset))
		{
			ThreadData->CompiledAssets.Add(Asset);
			EditorData->ClearErrorInfoForAllEdGraphs();

			if (!EditorData->bSuspendCompilationNotifications)
			{
				EditorData->OnCompileJobStarted();
				UUAFRigVMAsset::OnCompileJobStarted().Broadcast(Asset);
				EditorData->IncrementVMRecompileBracket();
			}
		}
	}
}

}

#undef LOCTEXT_NAMESPACE
