// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConnectionRemapCustomization_VCamWidget.h"

#include "UI/VCamWidget.h"

#include "Algo/AnyOf.h"
#include "Customization/IConnectionRemapUtils.h"
#include "DetailWidgetRow.h"
#include "LogVCamEditor.h"

#define LOCTEXT_NAMESPACE "FConnectionRemapCustomization_VCamWidget"

namespace UE::VCamCoreEditor
{
	TSharedRef<IConnectionRemapCustomization> FConnectionRemapCustomization_VCamWidget::Make()
	{
		return MakeShared<FConnectionRemapCustomization_VCamWidget>();
	}

	bool FConnectionRemapCustomization_VCamWidget::CanGenerateGroup(const FShouldGenerateArgs& Args) const
	{
		return Args.CustomizedWidget->Connections.Num() > 0
			&& (!Args.DisplaySettings.bOnlyShowManuallyConfiguredConnections
				|| Algo::AnyOf(Args.CustomizedWidget->Connections, [](const TPair<FName, FVCamConnection>& Pair)
				{
					return Pair.Value.bManuallyConfigureConnection;
				}));
	}

	void FConnectionRemapCustomization_VCamWidget::Customize(const FConnectionRemapCustomizationArgs& Args)
	{
		Widget = Args.CustomizedWidget;
		
		for (const TPair<FName, FVCamConnection>& Connection : Args.CustomizedWidget->Connections)
		{
			if (Args.DisplaySettings.bOnlyShowManuallyConfiguredConnections && !Connection.Value.bManuallyConfigureConnection)
			{
				continue;
			}
			
			const FName ConnectionName = Connection.Key;
			Args.Utils->AddConnection(FAddConnectionArgs{
				Args.WidgetGroup,
				ConnectionName,
				Connection.Value,
				FOnTargetSettingsChanged::CreateSP(this, &FConnectionRemapCustomization_VCamWidget::OnTargetSettingsChanged, ConnectionName),
				Args.Utils->GetRegularFont()
			});
		}
	}

	void FConnectionRemapCustomization_VCamWidget::OnTargetSettingsChanged(const FVCamConnectionTargetSettings& NewConnectionTargetSettings, FName ConnectionName) const
	{
		if (!NewConnectionTargetSettings.HasValidSettings())
		{
			return;
		}
		
		EConnectionUpdateResult Result = EConnectionUpdateResult::NoConnectionsUpdated;
		
		if (Widget.IsValid())
		{
			const TMap<FName, FVCamConnectionTargetSettings> NewConnectionTargets {{ ConnectionName, NewConnectionTargetSettings }};
			constexpr bool bReinitializeOnSuccess = true;
			Widget->UpdateConnectionTargets(NewConnectionTargets, bReinitializeOnSuccess, Result);
		}
		
		UE_CLOGF(Result == EConnectionUpdateResult::NoConnectionsUpdated, LogVCamEditor, Warning, "Failed to update connection %ls", *ConnectionName.ToString());
	}
}

#undef LOCTEXT_NAMESPACE