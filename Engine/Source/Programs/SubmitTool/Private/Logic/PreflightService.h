// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Logic/Services/Interfaces/IChangelistService.h"
#include "Logic/Services/Interfaces/IPreflightService.h"
#include "Logic/ProcessWrapper.h"
#include "Logic/Services/Interfaces/IDialogService.h"

class FSubmitToolServiceProvider;
class FModelInterface;
class IHttpRequest;

class FPreflightService final : public IPreflightService
{
public:
	FPreflightService() = delete;
	FPreflightService(
		const FHordeParameters& InSettings,
		FModelInterface* InModelInterface,
		TWeakPtr<FSubmitToolServiceProvider> InServiceProvider);
	~FPreflightService();

	virtual void RequestPreflight(const FString InTemplate = TEXT("")) override;
	virtual void FetchPreflightInfo(bool bRequeue = false, const FString& InOAuthToken = TEXT("")) override;

	virtual EPreflightServiceState GetState() const override { return State; }
	virtual bool IsRequestInProgress() const override { return State != EPreflightServiceState::Idle; }
	virtual const TUniquePtr<FPreflightList>& GetPreflightData() const override { return HordePreflights; }
	virtual const TMap<FString, FPreflightData>& GetUnlinkedPreflights() const override { return UnlinkedHordePreflights; }
	virtual const FString& GetHordeServerAddress() const override { return Definition.HordeServerAddress; }
	virtual const FString& GetDefaultPreflightTemplate() const override { return Definition.DefaultPreflightTemplate; }
	virtual bool GetIsHordeInformationReady() const override { return bHordeInformationReady; }

	virtual TArray<const FPreflightData*> GetTaggedPreflights() const override;
	virtual TMap<FString, FStringFormatArg> GetFormatParameters(const FString& InTemplate = FString()) override;
	virtual bool SelectPreflightTemplate(FPreflightTemplateDefinition& OutTemplate, bool bCheckShelveInstead = false) const override;

private:
	void QueueFetch(bool bRequeue, float InSeconds);

	void Requeue();

	void StartPreflight(const FString& InTemplate);
	FString GetAdditionalTasksString(const FPreflightTemplateDefinition& InTemplate, bool bCheckShelveInstead = false) const;
	FString GetQueryParamsString(const FPreflightTemplateDefinition& InTemplate, bool bCheckShelveInstead = false) const;
	void RefreshStreamName();

	void FetchUnlinkedPreflight(const FString& InPreflightId, bool bRequeue, const FString& InOAuthToken);

	EDialogFactoryResult ShowUpdatePreflightTagDialog() const;
	bool Tick(float DeltaTime);

	// Definitions from the ini
	const FHordeParameters Definition;

	// services we depend on
	TWeakPtr<FSubmitToolServiceProvider> ServiceProvider;
	FTag* PreflightTag;
	FModelInterface* ModelInterface;

	// local data
	bool bStopAskingTagUpdate = false;
	bool bHordeInformationReady = false;
	FDateTime LastRequest = FDateTime::MinValue();
	EPreflightServiceState State;
	FTSTicker::FDelegateHandle TickHandle;
	FString LastErrorMessage;
	TUniquePtr<FPreflightList> HordePreflights;
	TMap<FString, FPreflightData> UnlinkedHordePreflights;

	FString StreamName;
	FString TemplateId;

	// Fetch Preflight
	TSharedPtr<IHttpRequest> LinkedPFRequest = nullptr;
	TMap<FString, TSharedPtr<IHttpRequest>> UnlinkedPFRequests;
	int8 ActiveUnlinkedRequests = 0;
};

Expose_TNameOf(FPreflightService);