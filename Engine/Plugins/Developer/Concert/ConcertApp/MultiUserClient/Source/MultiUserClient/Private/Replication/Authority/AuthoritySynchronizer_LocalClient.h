// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IClientAuthoritySynchronizer.h"
#include "Templates/UnrealTemplate.h"

class IConcertSyncClient;

namespace UE::MultiUserClient::Replication
{
	class FAuthoritySynchronizer_LocalClient : public FAuthoritySynchronizer_Base
	{
	public:
		
		FAuthoritySynchronizer_LocalClient(TSharedRef<IConcertSyncClient> InClient);
		virtual ~FAuthoritySynchronizer_LocalClient() override;

		//~ Begin IClientAuthoritySynchronizer Interface
		virtual bool HasAuthorityOver(const FSoftObjectPath& ObjectPath) const override;
		virtual bool HasAnyAuthority() const override;
		//~ End IClientAuthoritySynchronizer Interface

	private:

		/** Needed to access IConcertClientReplicationManager */
		TSharedRef<IConcertSyncClient> Client;
		
		void OnAuthorityChanged() const;
	};
}


