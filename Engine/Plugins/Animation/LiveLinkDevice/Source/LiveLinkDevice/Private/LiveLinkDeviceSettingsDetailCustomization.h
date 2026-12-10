// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "UObject/WeakObjectPtr.h"
#include "PropertyHandle.h"

class ULiveLinkDevice;
class ULiveLinkDeviceSettings;
class ULiveLinkDeviceSubsystem;


/**
 * Detail customization for ULiveLinkDeviceSettings.
 * Validates that DisplayName is unique across all devices.
 */
class FLiveLinkDeviceSettingsDetailCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();

	//~ Begin IDetailCustomization interface
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	//~ End IDetailCustomization interface

private:

	FText GetDisplayName() const;
	bool OnVerifyDisplayNameChanged(const FText& InText, FText& OutErrorMessage) const;
	void SetDisplayName(const FText& InCommittedText, ETextCommit::Type InCommitType);

	TWeakObjectPtr<ULiveLinkDevice> WeakDevice;
	TSharedPtr<IPropertyHandle> DisplayNameHandle;
};
