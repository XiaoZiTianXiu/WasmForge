// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IO/IoDispatcherBackend.h"
#include "Templates/SharedPointer.h"

struct FAnalyticsEventAttribute;

namespace UE::IoStore
{

class IOnDemandHttpIoDispatcherBackend
	: public IIoDispatcherBackend
{
public:
	virtual ~IOnDemandHttpIoDispatcherBackend() = default;
	virtual void SetOptionalBulkDataEnabled(bool bEnabled) = 0;
	virtual void ReportAnalytics(TArray<FAnalyticsEventAttribute>& OutAnalyticsArray) const = 0;
};

TSharedPtr<IOnDemandHttpIoDispatcherBackend> MakeOnDemandHttpIoDispatcherBackend(class FOnDemandIoStore& IoStore);

} // namespace UE::IoStore
