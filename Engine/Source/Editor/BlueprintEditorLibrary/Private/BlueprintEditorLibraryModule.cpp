// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintEditorLibraryModule.h"

#include "BlueprintReferences/BlueprintEntryFamilies.h"
#include "BlueprintReferences/BlueprintPaletteIndex.h"
#include "Containers/Ticker.h"
#include "Delegates/IDelegateInstance.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "FBlueprintEditorLibraryModule"

namespace
{
	FDelegateHandle ModulesChangedHandle;
	FTSTicker::FDelegateHandle EntryFamilyReportHandle;

	// Warnings for entry family problems are coalesced to one report per tick, built from the same walk the queries use.
	void ScheduleEntryFamilyReport()
	{
		if (EntryFamilyReportHandle.IsValid())
		{
			return;
		}
		EntryFamilyReportHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[](float)
			{
				EntryFamilyReportHandle.Reset();
				UE::BlueprintReferences::Private::LogCurrentEntryFamilyProblems();
				return false;
			}));
	}
}

void FBlueprintEditorLibraryModule::StartupModule()
{
	// Entry families come from the node classes loaded, so a module that loads can add one or clash with one. A change only marks them stale;
	// an unloading module may have no code left to ask, and the next query or report walks the classes once.
	ScheduleEntryFamilyReport();
	ModulesChangedHandle = FModuleManager::Get().OnModulesChanged().AddLambda(
		[](FName, EModuleChangeReason Reason)
		{
			UE::BlueprintReferences::Private::MarkEntryFamiliesDirty();
			if (Reason == EModuleChangeReason::ModuleLoaded)
			{
				ScheduleEntryFamilyReport();
			}
		});
}

void FBlueprintEditorLibraryModule::ShutdownModule()
{
	// This function may be called during shutdown to clean up your module.  For modules that support dynamic reloading,
	// we call this function before unloading the module.	
	FModuleManager::Get().OnModulesChanged().Remove(ModulesChangedHandle);
	ModulesChangedHandle.Reset();
	FTSTicker::GetCoreTicker().RemoveTicker(EntryFamilyReportHandle);
	EntryFamilyReportHandle.Reset();
	UE::BlueprintReferences::ReleasePaletteSubscriptions();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FBlueprintEditorLibraryModule, BlueprintEditorLibrary)