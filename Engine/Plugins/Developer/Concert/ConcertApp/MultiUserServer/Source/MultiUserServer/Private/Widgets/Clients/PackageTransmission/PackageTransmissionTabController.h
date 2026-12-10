// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/Clients/Logging/LogScrollingDelegates.h"

class FEndpointToUserNameCache;
class FSpawnTabArgs;
class FTabManager;
class FWorkspaceItem;
class IConcertSyncServer;
class SDockTab;

namespace UE::MultiUserServer
{
	class FPackageTransmissionEntryTokenizer;
	class FPackageTransmissionModel;

	/** Manages a tab that displays a package transmission model */
	class FPackageTransmissionTabController
	{
	public:
		
		FPackageTransmissionTabController(
			FName TabId,
			TSharedRef<FTabManager> OwningTabManager,
			TSharedRef<FWorkspaceItem> WorkspaceItem,
			TSharedRef<FPackageTransmissionModel> TransmissionModel,
			TSharedRef<FEndpointToUserNameCache> EndpointToUserNameCache,
			FCanScrollToLog CanScrollToLogDelegate,
			FScrollToLog ScrollToLogDelegate
			);
		~FPackageTransmissionTabController();

	private:
		
		FName TabId;
		TSharedRef<FTabManager> OwningTabManager;
		TSharedRef<FPackageTransmissionModel> TransmissionModel;
		
		FCanScrollToLog CanScrollToLogDelegate;
		FScrollToLog ScrollToLogDelegate;
		
		TSharedRef<FPackageTransmissionEntryTokenizer> Tokenizer;

		TSharedRef<SDockTab> SpawnTab(const FSpawnTabArgs& SpawnTabArgs);
	};
}

