// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"
#include "Input/Reply.h"

#include "LiveLinkDevice.h"
#include "LiveLinkDeviceCapability_Connection.h"

#include "ToggleConnectActionCustomization.generated.h"

USTRUCT()
struct CPSLIVELINKDEVICE_API FToggleConnectAction
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid DeviceGuid;
};

class CPSLIVELINKDEVICE_API FToggleConnectActionCustomization : public IPropertyTypeCustomization
{
public:

	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, 
								 FDetailWidgetRow& InHeaderRow, 
								 IPropertyTypeCustomizationUtils& InCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, 
								   IDetailChildrenBuilder& InChildBuilder, 
								   IPropertyTypeCustomizationUtils& InCustomizationUtils) override;
private:

	void OnConnectionStatusChanged(ELiveLinkDeviceConnectionStatus InStatus);

	FText GetButtonName() const;
	FReply OnConnectButtonToggled();
	bool IsConnectButtonEnabled() const;

	EVisibility GetStopActionVisibility() const;
	FReply OnStopActionClicked();
	FText GetStopActionTooltip() const;

	TObjectPtr<ULiveLinkDevice> GetDevice() const;

	TSharedPtr<IPropertyHandle> PropertyHandle;
	TObjectPtr<ULiveLinkDevice> Device;
	std::atomic_bool bIsDisconnecting = false;
};