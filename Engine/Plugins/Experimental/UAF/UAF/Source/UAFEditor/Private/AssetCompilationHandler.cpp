// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetCompilationHandler.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "Editor.h"
#include "UAFCompilationScope.h"
#include "UncookedOnlyUtils.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "PIEAssetCompilationHandler.h"
#include "Logging/MessageLog.h"
#include "Settings/UAFEditorUserSettings.h"
#include "UObject/UObjectIterator.h"

namespace UE::UAF::Editor
{

IAssetCompilationHandler::FOnAssetCompiled& IAssetCompilationHandler::OnAssetCompiled()
{
	static FOnAssetCompiled AssetCompiledDelegate;
	return AssetCompiledDelegate;
}

FAssetCompilationHandler::FAssetCompilationHandler(const UObject* InAsset)
{
	check(InAsset && InAsset->IsA<UUAFRigVMAsset>());
}

void FAssetCompilationHandler::Compile(TSharedRef<Workspace::IWorkspaceEditor> InWorkspaceEditor, UObject* InAsset)
{
	UUAFRigVMAsset* AnimNextRigVMAsset = CastChecked<UUAFRigVMAsset>(InAsset);
	UncookedOnly::Compilation::RequestAssetCompilation(AnimNextRigVMAsset);
	OnCompileStatusChanged().ExecuteIfBound();
}

void FAssetCompilationHandler::SetAutoCompile(TSharedRef<Workspace::IWorkspaceEditor> InWorkspaceEditor, UObject* InAsset, bool bInAutoCompile)
{
	UUAFRigVMAsset* AnimNextRigVMAsset = CastChecked<UUAFRigVMAsset>(InAsset);
	UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(AnimNextRigVMAsset);
	EditorData->SetAutoVMRecompile(bInAutoCompile);
}

bool FAssetCompilationHandler::GetAutoCompile(TSharedRef<Workspace::IWorkspaceEditor> InWorkspaceEditor, const UObject* InAsset) const
{
	const UUAFRigVMAsset* AnimNextRigVMAsset = CastChecked<UUAFRigVMAsset>(InAsset);
	UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(AnimNextRigVMAsset);
	return EditorData->GetAutoVMRecompile();
}

FCompilationResult FAssetCompilationHandler::GetCompilationResult(TSharedRef<Workspace::IWorkspaceEditor> InWorkspaceEditor, const UObject* InAsset) const
{
	const UUAFRigVMAsset* AnimNextRigVMAsset = CastChecked<UUAFRigVMAsset>(InAsset);
	UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(AnimNextRigVMAsset);

	FCompilationResult Result;
	for(const TSharedRef<FTokenizedMessage>& Message : EditorData->GetLastCompileMessages())
	{
		const EMessageSeverity::Type Severity = Message->GetSeverity();
		if(Severity == EMessageSeverity::Error)
		{
			++Result.NumErrors;
		}
		else if(Severity == EMessageSeverity::Warning)
		{
			++Result.NumWarnings;
		}
	}

	if(EditorData->bErrorsDuringCompilation)
	{
		Result.Status = ECompileStatus::Error;
	}
	else if(EditorData->bWarningsDuringCompilation)
	{
		Result.Status = ECompileStatus::Warning;
	}
	else if(EditorData->IsDirtyForRecompilation())
	{
		Result.Status = ECompileStatus::Dirty;
	}
	else
	{
		Result.Status = ECompileStatus::UpToDate;
	}

	return Result;
}

bool FOutOfDateAssetCompilation::HandleOutOfDateAssets_Internal(const FRequestPlaySessionParams& InPlaySessionParams, TArray<UObject*>& OutAssetsWithErrors) const
{
	// Ignore if user opted not to auto compile on PIE
	if (!GetDefault<UUAFEditorUserSettings>()->bAutoCompileOutOfDateAssets)
	{
		return true;
	}

	OutAssetsWithErrors.Reset();

	for (TObjectIterator<UUAFRigVMAssetEditorData> UAFAssetEditorData; UAFAssetEditorData; ++UAFAssetEditorData)
	{
		if (UUAFRigVMAssetEditorData* EditorData = *UAFAssetEditorData)
		{
			if (UUAFRigVMAsset* Asset = UncookedOnly::FUtils::GetAsset(EditorData))
			{
				EditorData->RecompileVMIfRequired();

				if (EditorData->bErrorsDuringCompilation && EditorData->bDisplayCompilePIEWarning)
				{
					OutAssetsWithErrors.Add(Asset);
				}
			}
		}
	}

	if (OutAssetsWithErrors.Num())
	{
		if (!ShowCompilationErrorsDialog(OutAssetsWithErrors, NSLOCTEXT("UAF", "UAFCompilationTypeText", "UAF"), [](const TWeakObjectPtr<UObject>& InAssetToOpen)
		{
			check(InAssetToOpen.IsValid());
			GEditor->EditObject(InAssetToOpen.Get());
		}))
		{
			// TODO we do not have an equivalent of BP errors showing the compilation log
			return false;
		}
		
		// Mark asset to ignore asset errors until manually compiled
		for (UObject* Asset : OutAssetsWithErrors)
		{
			UncookedOnly::FUtils::GetEditorData(CastChecked<UUAFRigVMAsset>(Asset))->bDisplayCompilePIEWarning = false;
		}
	}

	return true;
}

}
