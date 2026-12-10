// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Parameters/SubmitToolParameters.h"
#include "Framework/SlateDelegates.h"
#include "Logic/Services/Interfaces/ISubmitToolService.h"

class FTasksService;
class FChangelistService;
class FIntegrationOptionBase;
class FTagService;
class FJiraService;
class FSwarmService;
class FSubmitToolServiceProvider;

class FIntegrationService final : public ISubmitToolService
{
public:
	FIntegrationService(const FIntegrationParameters& InParameters, TWeakPtr<FSubmitToolServiceProvider> InServiceProvider);

	void RequestIntegration(const FOnBooleanValueChanged OnComplete) const;

	const TMap<FString, TSharedPtr<FIntegrationOptionBase>>& GetIntegrationOptions() const
	{
		return IntegrationOptions;
	}

	bool ValidateIntegrationOptions(bool bSilent) const;

private:
	TMap<FString, TSharedPtr<FIntegrationOptionBase>> IntegrationOptions;

	FIntegrationParameters Parameters;
	TWeakPtr<FSubmitToolServiceProvider> ServiceProvider;
};

Expose_TNameOf(FIntegrationService);