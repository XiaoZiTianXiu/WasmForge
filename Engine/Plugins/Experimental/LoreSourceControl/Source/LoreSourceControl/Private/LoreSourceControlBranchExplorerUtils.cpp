// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlBranchExplorerUtils.h"
#include "Internationalization/Internationalization.h"
#include "Misc/DateTime.h"

#define LOCTEXT_NAMESPACE "LoreSourceControlBranchExplorerUtils"

namespace LoreSourceControlBranchExplorerUtils
{

TSharedPtr<FLoreBranchExplorerRevisionData> MakeRevisionData(const FLoreSourceControlSnapshot& InSnapshot)
{
	TSharedPtr<FLoreBranchExplorerRevisionData> Revision = MakeShared<FLoreBranchExplorerRevisionData>();
	Revision->Id = InSnapshot.Id;
	Revision->BranchId = InSnapshot.BranchId;
	Revision->Message = InSnapshot.Message;
	Revision->ParentIdSelf = InSnapshot.ParentIdSelf;
	Revision->ParentIdMerge = InSnapshot.ParentIdMerge;
	Revision->CreatedAt = InSnapshot.CreatedAt;
	Revision->Number = InSnapshot.Sequence;
	Revision->bIsSkipped = InSnapshot.bIsSkipped;

	if (!InSnapshot.MergedBy.IsEmpty())
	{
		Revision->CreatedBy.Id = InSnapshot.MergedById;
		Revision->CreatedBy.DisplayName = InSnapshot.MergedBy;
	}
	else if (!InSnapshot.CommittedBy.IsEmpty())
	{
		Revision->CreatedBy.Id = InSnapshot.CommittedById;
		Revision->CreatedBy.DisplayName = InSnapshot.CommittedBy;
	}
	else if (!InSnapshot.CreatedBy.IsEmpty())
	{
		Revision->CreatedBy.Id = InSnapshot.CreatedById;
		Revision->CreatedBy.DisplayName = InSnapshot.CreatedBy;
	}
	else
	{
		Revision->CreatedBy.DisplayName = LOCTEXT("UnknownUser", "[Unknown user]").ToString();
	}

	return Revision;
}

TSharedPtr<FLoreBranchExplorerRevisionData> MakeRevisionData(const TMap<FString, FString>& InDetails)
{
	FLoreSourceControlSnapshot Snapshot;
	Snapshot.Id = InDetails.FindRef(TEXT("id"));
	Snapshot.BranchId = InDetails.FindRef(TEXT("branch_id"));
	Snapshot.Message = InDetails.FindRef(TEXT("message"));
	Snapshot.CreatedBy = InDetails.FindRef(TEXT("created_by"));
	Snapshot.CreatedById = InDetails.FindRef(TEXT("created_by_id"));
	Snapshot.CommittedBy = InDetails.FindRef(TEXT("committed_by"));
	Snapshot.CommittedById = InDetails.FindRef(TEXT("committed_by_id"));
	Snapshot.MergedBy = InDetails.FindRef(TEXT("merged_by"));
	Snapshot.MergedById = InDetails.FindRef(TEXT("merged_by_id"));
	FDateTime::Parse(InDetails.FindRef(TEXT("created_at")), Snapshot.CreatedAt);
	Snapshot.Sequence = 0;
	LexFromString(Snapshot.Sequence, *InDetails.FindRef(TEXT("sequence")));
	Snapshot.Size = 0;
	Snapshot.PromotedFromSequence = 0;
	Snapshot.bIsSkipped = InDetails.FindRef(TEXT("is_skipped")) == TEXT("True");

	return MakeRevisionData(Snapshot);
}

} // namespace LoreSourceControlBranchExplorerUtils

#undef LOCTEXT_NAMESPACE
