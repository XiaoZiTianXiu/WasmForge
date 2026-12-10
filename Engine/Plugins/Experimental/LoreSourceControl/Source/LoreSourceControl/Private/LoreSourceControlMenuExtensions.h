// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ISourceControlProvider.h"

struct FToolMenuSection;

class FLoreSourceControlMenuExtensions
{
public:
	const FName SourceControlHistoryContextMenuName = TEXT("RevisionControl.History.ContextMenu");
	const FName SourceControlBranchHistoryContextMenuName = TEXT("RevisionControl.BranchHistory.ContextMenu");

	FLoreSourceControlMenuExtensions();
	~FLoreSourceControlMenuExtensions();

	void RegisterMenuExtensions();
	void UnregisterMenuExtensions();

private:
	void RegisterProviderChangedHandler();
	void UnregisterProviderChangedHandler();
	void OnSourceControlProviderChanged(ISourceControlProvider& OldProvider, ISourceControlProvider& NewProvider);

	void AddMenuExtensions();
	void RemoveMenuExtensions();

	bool FindItem(FToolMenuSection& InSection, FString& FileName, FString& Revision);

	static void SyncSingleFile(const FString& FileName, const FString& Revision);

	FDelegateHandle SourceControlProviderChangedHandle;
};