// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logic/Services/Interfaces/ISubmitToolService.h"
#include "AnalyticsEventAttribute.h"

class ITelemetryService : public ISubmitToolService
{
public:
	virtual void Start(const FString& InCurrentStream) const = 0;
	virtual void BlockFlush(float InTimeout) const = 0;
	virtual void SubmitSucceeded(TArray<FAnalyticsEventAttribute>&& InAttribs) const = 0;
	virtual void CustomEvent(const FString& InEventName, const TArray<FAnalyticsEventAttribute>& InAttributes) const = 0;
	virtual void Exit() = 0;
};

Expose_TNameOf(ITelemetryService);
