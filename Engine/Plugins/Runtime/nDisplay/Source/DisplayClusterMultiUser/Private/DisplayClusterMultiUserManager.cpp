// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterMultiUserManager.h"
#include "DisplayClusterMultiUserLog.h"
#include "DisplayClusterMultiUserSettings.h"

#include "IConcertClientTransactionBridge.h"
#include "IDisplayClusterConfiguration.h"

#include "IConcertSyncClient.h"
#include "IConcertSyncClientModule.h"

#define NDISPLAY_MULTIUSER_TRANSACTION_FILTER TEXT("DisplayClusterMultiUser")

FDisplayClusterMultiUserManager::FDisplayClusterMultiUserManager()
{
	const TSharedPtr<IConcertSyncClient> ConcertSyncClient = IConcertSyncClientModule::Get().GetClient(TEXT("MultiUser"));
	if (ConcertSyncClient.IsValid())
	{
		IConcertClientTransactionBridge* Bridge = ConcertSyncClient->GetTransactionBridge();
		check(Bridge != nullptr);

		Bridge->RegisterTransactionFilter(NDISPLAY_MULTIUSER_TRANSACTION_FILTER,
			FOnFilterTransactionDelegate::CreateRaw(this, &FDisplayClusterMultiUserManager::ShouldObjectBeTransacted));
		Bridge->OnApplyTransaction().AddRaw(this, &FDisplayClusterMultiUserManager::OnApplyRemoteTransaction);
	}
}

FDisplayClusterMultiUserManager::~FDisplayClusterMultiUserManager()
{
	const TSharedPtr<IConcertSyncClient> ConcertSyncClient = IConcertSyncClientModule::Get().GetClient(TEXT("MultiUser"));
	if (ConcertSyncClient.IsValid())
	{
		IConcertClientTransactionBridge* Bridge = ConcertSyncClient->GetTransactionBridge();
		check(Bridge != nullptr);

		Bridge->UnregisterTransactionFilter(NDISPLAY_MULTIUSER_TRANSACTION_FILTER);
		Bridge->OnApplyTransaction().RemoveAll(this);
	}
}

void FDisplayClusterMultiUserManager::OnApplyRemoteTransaction(ETransactionNotification Notification, const bool bIsSnapshot)
{
	IDisplayClusterConfiguration& Config = IDisplayClusterConfiguration::Get();
	if (Notification == ETransactionNotification::Begin && bIsSnapshot)
	{
		Config.SetIsSnapshotTransacting(true);
	}
	else if (bIsSnapshot)
	{
		Config.SetIsSnapshotTransacting(false);
	}
}

ETransactionFilterResult FDisplayClusterMultiUserManager::ShouldObjectBeTransacted(const FConcertTransactionFilterArgs& FilterArgs)
{
	// The rules, including the project's additional and excluded classes, are in UDisplayClusterMultiUserSettings.
	// Asset (template) edits reach stages through UDisplayClusterConfigurationData_Base propagation; templates stay excluded.
	const UObject* ObjectToFilter = FilterArgs.ObjectToFilter;
	switch (GetDefault<UDisplayClusterMultiUserSettings>()->GetFilterResult(ObjectToFilter, FilterArgs.Package))
	{
	case EDisplayClusterMultiUserFilterResult::Include:
		UE_LOGF(LogDisplayClusterMultiUser, Log, "FDisplayClusterMultiUser transaction for object: %ls", *GetNameSafe(ObjectToFilter));
		return ETransactionFilterResult::IncludeObject;

	case EDisplayClusterMultiUserFilterResult::Exclude:
		UE_LOGF(LogDisplayClusterMultiUser, Verbose, "FDisplayClusterMultiUser excluded object: %ls", *GetNameSafe(ObjectToFilter));
		return ETransactionFilterResult::ExcludeObject;

	default:
		return ETransactionFilterResult::UseDefault;
	}
}
