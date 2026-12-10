// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlTEDS.h"

#include "ISourceControlModule.h"
#include "LoreSourceControlCVars.h"
#include "DataStorage/Handles.h"
#include "DataStorage/Features.h"
#include "Elements/Columns/TedsRevisionControlColumns.h"
#include "Elements/Columns/TypedElementLabelColumns.h"
#include "Elements/Columns/TypedElementPackageColumns.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "TedsRevisionControlStateHelper.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#if SOURCE_CONTROL_WITH_SLATE
#include "Textures/SlateIcon.h"
#endif

namespace LoreSourceControlTEDS::Diagnostics
{

static const TCHAR* ToDebugString(ELoreState InState)
{
	switch (InState)
	{
	case ELoreState::Unknown:   return TEXT("Unknown");
	case ELoreState::Unchanged: return TEXT("Unchanged");
	case ELoreState::Added:     return TEXT("Added");
	case ELoreState::Deleted:   return TEXT("Deleted");
	case ELoreState::Modified:  return TEXT("Modified");
	case ELoreState::Ignored:   return TEXT("Ignored");
	}
	return TEXT("<invalid>");
}

static const TCHAR* ToDebugString(ELoreConflictState InState)
{
	switch (InState)
	{
	case ELoreConflictState::None:     return TEXT("None");
	case ELoreConflictState::Conflict: return TEXT("Conflict");
	case ELoreConflictState::Resolved: return TEXT("Resolved");
	}
	return TEXT("<invalid>");
}

static const TCHAR* ToDebugString(ESCCModification InModification)
{
	switch (InModification)
	{
	case ESCCModification::None:       return TEXT("None");
	case ESCCModification::Conflicted: return TEXT("Conflicted");
	case ESCCModification::Modified:   return TEXT("Modified");
	case ESCCModification::Added:      return TEXT("Added");
	case ESCCModification::Removed:    return TEXT("Removed");
	case ESCCModification::NotInDepot: return TEXT("NotInDepot");
	}
	return TEXT("<invalid>");
}

// Package rows carry no back-pointer to the object rows that reference them, so the Outliner label
// has to be recovered by scanning rows that own an FTypedElementPackageReference. Every component of
// an OFPA actor references that actor's package, so this is restricted to FTedsPrimaryPackageObjectTag
// rows - the one object that owns the package, which is also the row the Outliner shows.
static void BuildPackageRowToLabelMap(
	UE::Editor::DataStorage::ICoreProvider& DataStorage,
	TMultiMap<UE::Editor::DataStorage::RowHandle, FString>& OutMap)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	static QueryHandle LabelQuery = InvalidQueryHandle;
	if (LabelQuery == InvalidQueryHandle)
	{
		LabelQuery = DataStorage.RegisterQuery(
			Select()
				.ReadOnly<FTypedElementPackageReference, FTypedElementLabelColumn>()
			.Where()
				.All<FTedsPrimaryPackageObjectTag>()
			.Compile());
	}

	if (LabelQuery == InvalidQueryHandle)
	{
		return;
	}

	DataStorage.RunQuery(LabelQuery, CreateDirectQueryCallbackBinding(
		[&OutMap](const IDirectQueryContext& Context, const FTypedElementPackageReference* PackageRefs, const FTypedElementLabelColumn* Labels)
		{
			const uint32 RowCount = Context.GetRowCount();
			for (uint32 Index = 0; Index < RowCount; ++Index)
			{
				OutMap.Add(PackageRefs[Index].Row, Labels[Index].Label);
			}
		}));
}

static FString DescribeLabels(
	const TMultiMap<UE::Editor::DataStorage::RowHandle, FString>& InMap,
	UE::Editor::DataStorage::RowHandle InPackageRow)
{
	TArray<FString> Labels;
	InMap.MultiFind(InPackageRow, Labels);

	if (Labels.IsEmpty())
	{
		return FString(TEXT("<no labelled row references this package>"));
	}

	// Belt and braces: the primary-object filter should already leave one label per package, but a
	// duplicate here would otherwise make the line unreadable again.
	TSet<FString> Seen;
	TArray<FString> UniqueLabels;
	for (const FString& Label : Labels)
	{
		bool bAlreadySeen = false;
		Seen.Add(Label, &bAlreadySeen);
		if (!bAlreadySeen)
		{
			UniqueLabels.Add(Label);
		}
	}

	return FString::Join(UniqueLabels, TEXT(" | "));
}

static void LogState(
	const FLoreSourceControlState& State,
	const FSccStateColumn& StateColumn,
	UE::Editor::DataStorage::RowHandle Row,
	const FString& Labels)
{
	UE_LOGF(LogSourceControl, Log,
		"SCC state | File='%ls' Row=%llu Labels='%ls'\n"
		"    raw    : State=%ls Conflict=%ls Resolve=%d bAtHead=%d bLocked=%d bLockedByOther=%d bExclusive=%d bMergeable=%d bMerged=%d bExtended=%d OtherUserLocked='%ls'\n"
		"    preds  : IsSourceControlled=%d IsModified=%d IsAdded=%d IsDeleted=%d IsConflicted=%d IsMerged=%d IsCheckedOut=%d IsCheckedOutOther=%d IsCurrent=%d IsIgnored=%d IsUnknown=%d\n"
		"    column : Modification=%ls bIsLocked=%d bIsExternallyLocked=%d bIsExternallyEdited=%d bIsNotCurrent=%d bIsMerged=%d Icon='%ls' IconOverlay='%ls'",
		*State.GetFilename(),
		Row,
		*Labels,
		ToDebugString(State.State),
		ToDebugString(State.ConflictState),
		static_cast<int32>(State.ResolveState),
		State.bAtHead ? 1 : 0,
		State.bLocked ? 1 : 0,
		State.bLockedByOther ? 1 : 0,
		State.bExclusive ? 1 : 0,
		State.bMergeable ? 1 : 0,
		State.bMerged ? 1 : 0,
		State.bExtended ? 1 : 0,
		*State.OtherUserLocked,
		State.IsSourceControlled() ? 1 : 0,
		State.IsModified() ? 1 : 0,
		State.IsAdded() ? 1 : 0,
		State.IsDeleted() ? 1 : 0,
		State.IsConflicted() ? 1 : 0,
		State.IsMerged() ? 1 : 0,
		State.IsCheckedOut() ? 1 : 0,
		State.IsCheckedOutOther(nullptr) ? 1 : 0,
		State.IsCurrent() ? 1 : 0,
		State.IsIgnored() ? 1 : 0,
		State.IsUnknown() ? 1 : 0,
		ToDebugString(StateColumn.Modification),
		StateColumn.bIsLocked ? 1 : 0,
		StateColumn.bIsExternallyLocked ? 1 : 0,
		StateColumn.bIsExternallyEdited ? 1 : 0,
		StateColumn.bIsNotCurrent ? 1 : 0,
		StateColumn.bIsMerged ? 1 : 0,
		*StateColumn.IconStyleName.ToString(),
		*StateColumn.IconOverlayName.ToString());
}

}

namespace LoreSourceControlTEDS
{

void UpdateEditorDataStorage(const TArray<FLoreSourceControlState>& InStates)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::RevisionControl;

	TRACE_CPUPROFILER_EVENT_SCOPE(UpdateEditorDataStorage);

	ICoreProvider* DataStorage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);
	if (!DataStorage)
	{
		return;
	}

	const double TimeStarted = FPlatformTime::Seconds();

	const bool bLogStateUpdates = LoreSourceControlCVars::CVarLoreRevisionControlTedsLogStateUpdates.GetValueOnGameThread();

	TMultiMap<RowHandle, FString> PackageRowToLabel;
	if (bLogStateUpdates)
	{
		Diagnostics::BuildPackageRowToLabelMap(*DataStorage, PackageRowToLabel);
		UE_LOGF(LogSourceControl, Log, "UpdateEditorDataStorage: %d state(s) incoming, %d labelled package reference(s) known",
			InStates.Num(), PackageRowToLabel.Num());
	}

	for (const FLoreSourceControlState& State : InStates)
	{
		const RowHandle Row = FindOrAddPackageRow(*DataStorage, State.GetFilename());
		if (Row == InvalidRowHandle)
		{
			UE_CLOGF(bLogStateUpdates, LogSourceControl, Warning, "SCC state | File='%ls' skipped: no package row (package table not registered yet)",
				*State.GetFilename());
			continue;
		}

		FSccStateColumn StateColumn;

		if (State.IsSourceControlled())
		{
			// Modification priority: later matches overwrite earlier ones, matching the
			// original call-order (Conflicted > Removed > Added > Modified). No match
			// leaves Modification == ESCCModification::None.
			if (State.IsModified())   StateColumn.Modification = ESCCModification::Modified;
			if (State.IsAdded())      StateColumn.Modification = ESCCModification::Added;
			if (State.IsDeleted())    StateColumn.Modification = ESCCModification::Removed;
			if (State.IsConflicted()) StateColumn.Modification = ESCCModification::Conflicted;

			if (State.bExtended)
			{
				const bool bIsCheckedOutByOther = State.IsCheckedOutOther(nullptr);
				if (bIsCheckedOutByOther)
				{
					StateColumn.bIsExternallyLocked = true;
				}
				StateColumn.bIsLocked = State.IsCheckedOut();
				StateColumn.bIsExternallyEdited = bIsCheckedOutByOther;
			}

			StateColumn.bIsNotCurrent = !State.IsCurrent();
			StateColumn.bIsMerged = State.IsMerged();
		}
		else
		{
			StateColumn.Modification = ESCCModification::NotInDepot;
		}

	#if SOURCE_CONTROL_WITH_SLATE
		const FSlateIcon Icon = State.GetIcon();
		StateColumn.IconStyleSetName = Icon.GetStyleSetName();
		StateColumn.IconStyleName    = Icon.GetStyleName();
		StateColumn.IconOverlayName  = Icon.GetOverlayStyleName();
		StateColumn.DisplayTooltip   = State.GetDisplayTooltip();
	#endif // SOURCE_CONTROL_WITH_SLATE

		if (bLogStateUpdates)
		{
			Diagnostics::LogState(State, StateColumn, Row, Diagnostics::DescribeLabels(PackageRowToLabel, Row));
		}

		ApplySccStateUpdate(*DataStorage, Row, StateColumn);
	}

	const double TimeTaken = FPlatformTime::Seconds() - TimeStarted;

	UE_CLOGF(TimeTaken > 1.f, LogSourceControl, Log, "UpdateEditorDataStorage on %d file(s) took %.2fs.", InStates.Num(), TimeTaken);
}

}
