// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "LoreSourceControlSchema.h"

namespace LoreSourceControlHandlers
{
	bool CanRevertAllChanges();
	bool RevertAllChanges();

	bool SwitchBranch(const FString& InRepositoryRoot, const FString& InTargetBranch, const FString& InTargetRevisionId = FString());
	bool BackupAndSwitchBranch(const FString& InRepositoryRoot, const FString& InTargetBranch, const FString& InTargetRevisionId = FString());
	bool CanSwitchBranch(const FString& InRepositoryRoot, const FString& InTargetBranch, bool bConsiderPersonalBranches, FText* OutErrorMessage = nullptr);
	bool CanSwitchBranch(const FString& InRepositoryRoot, const FString& InTargetBranch, FText* OutErrorMessage = nullptr);

	/** If merging branch is not given, will validate general cases and not check for same branch, etc. */
	bool CanMergeBranch(const FString& InRepositoryRoot, const FString* InMergingBranch = nullptr, FText* OutErrorMessage = nullptr);
	bool MergeBranch(const FString& InRepositoryRoot, const FString& InMergingBranch);

	bool CanCreateBranch(const FString& InRepositoryRoot, FText* OutErrorMessage = nullptr);
	bool CreateBranch(const FString& InRepositoryRoot, const FString& InBranchName, const FString& InParentBranchId);

	bool CanArchiveBranch(const FString& InRepositoryRoot, const FString& InTargetBranchId, FText* OutErrorMessage = nullptr);
	bool ArchiveBranch(const FString& InRepositoryRoot, const FString& InTargetBranchId);

	bool CanUnarchiveBranch(const FString& InRepositoryRoot, const FString& InTargetBranchId, FText* OutErrorMessage = nullptr);
	bool UnarchiveBranch(const FString& InRepositoryRoot, const FString& InTargetBranchId);

	void DisplaySourceControlOperationNotification(const FText& Message, SNotificationItem::ECompletionState CompletionState);

	bool CanBackupLocalChanges();
	bool BackupLocalChanges(bool bInInteractive);
}
