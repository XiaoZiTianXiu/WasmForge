// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureManagerUnrealEndpointManager.h"

#include "LiveLinkHubApplicationMode.h"

#include "Framework/Docking/TabManager.h"
#include "Templates/SharedPointer.h"

#include "Async/CaptureTimerManager.h"

#include "IMessageContext.h"
#include "WorkflowOrientedApp/WorkflowTabManager.h"

#include "CaptureManagerStyle.h"


class FCommunicationManager;
class SCaptureManagerMainTabView;
class SDockTab;

class FLiveLinkHubCaptureManagerMode : public FLiveLinkHubApplicationMode
{
public:
	FLiveLinkHubCaptureManagerMode(TSharedPtr<FLiveLinkHubApplicationBase> App);
	virtual ~FLiveLinkHubCaptureManagerMode();

	//~ Begin FLiveLinkHubApplicationMode interface
	virtual FSlateIcon GetModeIcon() const override
	{
		return FSlateIcon(FCaptureManagerStyle::Get().GetStyleSetName(), TEXT("CaptureManagerIcon"));
	}

	virtual TArray<TSharedRef<SWidget>> GetStatusBarWidgets_Impl() override;
	//~ End FLiveLinkHubApplicationMode interface
private:
	FText GetDiscoveredClientsText() const;

private:
	TSharedRef<UE::CaptureManager::FUnrealEndpointManager> UnrealEndpointManager;
	TSharedPtr<class FCaptureManagerPanelController> CaptureManagerPanelController;
};

