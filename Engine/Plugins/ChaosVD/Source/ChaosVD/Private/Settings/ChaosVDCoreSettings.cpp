// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Settings/ChaosVDCoreSettings.h"

#include "Misc/ConfigContext.h"
#include "Widgets/SChaosVDPlaybackViewport.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosVDCoreSettings)


UChaosVDSettingsObjectBase::UChaosVDSettingsObjectBase()
{
	
}

void UChaosVDSettingsObjectBase::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	UObject::PostEditChangeProperty(PropertyChangedEvent);

	BroadcastSettingsChanged();
}

void UChaosVDSettingsObjectBase::PostEditUndo()
{
	UObject::PostEditUndo();
	BroadcastSettingsChanged();
}

void UChaosVDSettingsObjectBase::OverridePerObjectConfigSection(FString& SectionName)
{
	if (OverrideConfigSectionName.IsEmpty())
	{
		OverrideConfigSectionName = GetClass()->GetPathName() + TEXT(" Instance");
	}

	SectionName = OverrideConfigSectionName;
}

void UChaosVDSettingsObjectBase::BroadcastSettingsChanged()
{
	SettingsChangedDelegate.Broadcast(this);

	constexpr bool bAllowCopyToDefaultObject = false;
	SaveConfig(CPF_Config,nullptr, GConfig, bAllowCopyToDefaultObject);
}

void UChaosVDVisualizationSettingsObjectBase::BroadcastSettingsChanged()
{
	Super::BroadcastSettingsChanged();

	// All geometry related operations are queued and de-duplicated at the end of the frame before being applied
	// Therefore we need to wait one frame to invalidate the viewport
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float DeltaTime)
	{
		SChaosVDPlaybackViewport::ExecuteExternalViewportInvalidateRequest();
		return false;
	}));
}

bool UChaosVDVisualizationSettingsObjectBase::CanVisualizationFlagBeChangedByUI(uint32 Flag)
{
	return true;
}
