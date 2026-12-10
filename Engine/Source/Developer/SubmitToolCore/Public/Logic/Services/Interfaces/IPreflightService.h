// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logic/Services/Interfaces/ISubmitToolService.h"
#include "Models/PreflightData.h"
#include "Parameters/SubmitToolParameters.h"

enum class EPreflightServiceState
{
	Idle,
	WaitingForShelf,
	StartPreflight,
	Error,
};

class IPreflightService : public ISubmitToolService
{
public:
	// State
	virtual EPreflightServiceState GetState() const = 0;
	virtual bool IsRequestInProgress() const = 0;
	virtual bool GetIsHordeInformationReady() const = 0;

	// Data accessors
	virtual const TUniquePtr<FPreflightList>& GetPreflightData() const = 0;
	virtual const TMap<FString, FPreflightData>& GetUnlinkedPreflights() const = 0;
	virtual TArray<const FPreflightData*> GetTaggedPreflights() const = 0;

	// Config / template accessors
	virtual const FString& GetHordeServerAddress() const = 0;
	virtual const FString& GetDefaultPreflightTemplate() const = 0;
	virtual bool SelectPreflightTemplate(FPreflightTemplateDefinition& OutTemplate, bool bCheckShelveInstead = false) const = 0;
	virtual TMap<FString, FStringFormatArg> GetFormatParameters(const FString& InTemplate = FString()) = 0;

	// Actions
	virtual void RequestPreflight(const FString InTemplate = TEXT("")) = 0;
	virtual void FetchPreflightInfo(bool bRequeue = false, const FString& InOAuthToken = TEXT("")) = 0;

	// Delegates — non-virtual, storage lives here and is inherited by the concrete class
	FOnPreflightDataUpdated OnPreflightDataUpdated;
	FSimpleMulticastDelegate OnHordeConnectionFailed;
};

Expose_TNameOf(IPreflightService);
