// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnalyticsProviderConfigurationDelegate.h"
#include "AnalyticsET.h"
#include "IAnalyticsProviderET.h"
#include "Logic/Services/Interfaces/ITelemetryService.h"

class FStandAloneTelemetry : public ITelemetryService
{
public:
	FStandAloneTelemetry(const FString& InUrl, const FGuid& InSessionID);
	virtual ~FStandAloneTelemetry();
	virtual void Start(const FString& InCurrentStream) const override;
	virtual void BlockFlush(float InTimeout) const override;
	virtual void SubmitSucceeded(TArray<FAnalyticsEventAttribute>&& InAttribs) const override;
	virtual void CustomEvent(const FString& InEventId, const TArray<FAnalyticsEventAttribute>& InAttribs) const override;
	virtual void Exit() override;

private:
	TSharedPtr<IAnalyticsProviderET> Provider;
	bool bExiting = false;
};
