// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "AutomationControllerSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AutomationControllerSettings)

DEFINE_LOG_CATEGORY_STATIC(LogAutomationControllerSettings, Log, All)

UAutomationControllerSettings::UAutomationControllerSettings(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, bSuppressLogErrors(false)
	, bSuppressLogWarnings(false)
	, bElevateLogWarningsToErrors(true)
	, bKeepPIEOpen(false)
	, bAutoExpandSingleItemSubgroups(true)
	, bSortTestsByFailure(false)
	, bPruneLogsOnSuccess(true)
	, bTreatLogWarningsAsTestErrors(true)
	, GameInstanceLostTimerSeconds(300.0f)
	, bResetTelemetryStorageOnNewSession(false)
{
}

void UAutomationControllerSettings::PostInitProperties()
{
	Super::PostInitProperties();

	if (!bTreatLogWarningsAsTestErrors)
	{
		UE_LOGF(LogAutomationControllerSettings, Warning, "UAutomationControllerSettings::bTreatLogWarningsAsTestErrors is deprecated. Use bElevateLogWarningsToErrors instead.");
		bElevateLogWarningsToErrors = false;
	}
}
