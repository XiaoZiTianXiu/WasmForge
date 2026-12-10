// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

#define UE_API PROJECTLAUNCHER_API

class ITargetDeviceProxy;
class ITargetDeviceProxyManager;

namespace PlatformInfo
{
	struct FTargetPlatformInfo;
}

class SCustomLaunchDeviceWidgetBase
	: public SCompoundWidget
{
public:
	DECLARE_DELEGATE_OneParam(FOnSelectionChanged, TArray<FString> );

public:
	UE_API void Construct();
	UE_API ~SCustomLaunchDeviceWidgetBase();

	UE_API void RefreshDeviceList();
	UE_API void OnSelectedPlatformChanged();

protected:
	virtual void OnDeviceListRefreshed() {};

	TAttribute<TArray<FString>> Platforms;
	TAttribute<TArray<FString>> SelectedDevices;
	FOnSelectionChanged OnSelectionChanged;
	bool bAllPlatforms = false;

	UE_API void OnDeviceProxyAdded(const TSharedRef<ITargetDeviceProxy>& DeviceProxy);
	UE_API void OnDeviceProxyRemoved(const TSharedRef<ITargetDeviceProxy>& DeviceProxy);

	UE_API const TSharedRef<ITargetDeviceProxyManager> GetDeviceProxyManager() const;

	UE_API const PlatformInfo::FTargetPlatformInfo* GetPlatformInfoForDeviceID( const FString& DeviceID ) const;
	UE_API FText GetDisplayNameForDevice( const TSharedPtr<FString>& DeviceID ) const;

	/**
	 * Device IDs are <Variant>@<Device>, so one device has a different ID for each of its platform variants.
	 * Returns true if both IDs are for the same device, whichever variants they name.
	 * The device for ListedDeviceID must be connected to match a different variant; otherwise only an identical ID matches.
	 */
	UE_API bool IsSameDevice( const FString& ListedDeviceID, const FString& OtherDeviceID ) const;

	TSet<FString> KnownDeviceIDs;
	TArray<TSharedPtr<FString>> AllDeviceIDs;

};

#undef UE_API
