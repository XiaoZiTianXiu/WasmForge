// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Online/EpicProductUserIdResolver.h"
#include "Online/OnlineComponent.h"

namespace UE::Online {

class FEpicProductUserIdResolverEOSGS : public TOnlineComponent<IEpicProductUserIdResolver>
{
public:
	FEpicProductUserIdResolverEOSGS(class FOnlineServicesEOSGS& InServices);

	// Begin IEpicProductUserIdResolver
	virtual TFuture<FAccountId> ResolveAccountId(const FAccountId LocalAccountId, const EOS_ProductUserId ProductUserId) override;
	virtual TFuture<TArray<FAccountId>> ResolveAccountIds(const FAccountId LocalAccountId, const TArray<EOS_ProductUserId>& ProductUserIds) override;
	// End IEpicProductUserIdResolver
};

/* UE::Online */ }
