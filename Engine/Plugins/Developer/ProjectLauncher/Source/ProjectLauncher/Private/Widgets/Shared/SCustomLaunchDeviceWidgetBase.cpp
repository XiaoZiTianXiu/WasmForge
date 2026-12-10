// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/Shared/SCustomLaunchDeviceWidgetBase.h"

#include "ITargetDeviceProxy.h"
#include "ITargetDeviceProxyManager.h"
#include "ITargetDeviceServicesModule.h"
#include "PlatformInfo.h"
#include "Modules/ModuleManager.h"
#include "Algo/StableSort.h"
#include "Model/ProjectLauncherModel.h"

void SCustomLaunchDeviceWidgetBase::Construct()
{
	const TSharedRef<ITargetDeviceProxyManager> DeviceProxyManager = GetDeviceProxyManager();
	DeviceProxyManager->OnProxyAdded().AddSP(this, &SCustomLaunchDeviceWidgetBase::OnDeviceProxyAdded);
	DeviceProxyManager->OnProxyRemoved().AddSP(this, &SCustomLaunchDeviceWidgetBase::OnDeviceProxyRemoved);

	RefreshDeviceList();
}


SCustomLaunchDeviceWidgetBase::~SCustomLaunchDeviceWidgetBase()
{
	const TSharedRef<ITargetDeviceProxyManager>& DeviceProxyManager = GetDeviceProxyManager();
	DeviceProxyManager->OnProxyAdded().RemoveAll(this);
	DeviceProxyManager->OnProxyRemoved().RemoveAll(this);
}


void SCustomLaunchDeviceWidgetBase::OnDeviceProxyAdded(const TSharedRef<ITargetDeviceProxy>& DeviceProxy)
{
	RefreshDeviceList();
}



void SCustomLaunchDeviceWidgetBase::OnDeviceProxyRemoved(const TSharedRef<ITargetDeviceProxy>& DeviceProxy)
{
	RefreshDeviceList();
}



void SCustomLaunchDeviceWidgetBase::RefreshDeviceList()
{
	// gather device proxies for all required platforms
	TArray<FString> RequiredPlatforms = Platforms.Get();
	TArray<TSharedPtr<ITargetDeviceProxy>> DeviceProxyList;
	if (bAllPlatforms)
	{
		for (const PlatformInfo::FTargetPlatformInfo* PlatformInfo : PlatformInfo::GetVanillaPlatformInfoArray())
		{
			TArray<TSharedPtr<ITargetDeviceProxy>> PlatformDeviceProxyList;
			GetDeviceProxyManager()->GetProxies(PlatformInfo->Name, false, PlatformDeviceProxyList);

			for (TSharedPtr<ITargetDeviceProxy> DeviceProxy : PlatformDeviceProxyList)
			{
				DeviceProxyList.AddUnique(DeviceProxy);
			}
		}
	}
	else
	{
		for (const FString& Platform : RequiredPlatforms)
		{
			const PlatformInfo::FTargetPlatformInfo* PlatformInfo = PlatformInfo::FindPlatformInfo(FName(Platform));
			if (PlatformInfo != nullptr)
			{
				TArray<TSharedPtr<ITargetDeviceProxy>> PlatformDeviceProxyList;
				GetDeviceProxyManager()->GetProxies(PlatformInfo->Name, false, PlatformDeviceProxyList);

				for (TSharedPtr<ITargetDeviceProxy> DeviceProxy : PlatformDeviceProxyList)
				{
					DeviceProxyList.AddUnique(DeviceProxy);
				}
			}
		}
	}

	// remember all selected devices we've seeen
	for (const FString& DeviceID : SelectedDevices.Get())
	{
		KnownDeviceIDs.Add(DeviceID);
	}

	// add the device proxies
	TArray<FString> DeviceIDs;
	for (const TSharedPtr<ITargetDeviceProxy>& DeviceProxy : DeviceProxyList)
	{
		FString DeviceID = DeviceProxy->GetTargetDeviceId(NAME_None);
		DeviceIDs.Add(DeviceID);
		KnownDeviceIDs.Add(DeviceID);
	}

	// add all known devices (these will include devices that have been disconnected or not discovered yet)
	for (const FString& DeviceID : KnownDeviceIDs)
	{
		// a selected ID can name another variant of a listed device (the launcher saves the variant it launched)
		if (!DeviceIDs.ContainsByPredicate([this, &DeviceID](const FString& ListedDeviceID) { return IsSameDevice(ListedDeviceID, DeviceID); }))
		{
			const PlatformInfo::FTargetPlatformInfo* PlatformInfo = GetPlatformInfoForDeviceID(DeviceID);
			if (bAllPlatforms || PlatformInfo == nullptr || RequiredPlatforms.Contains(PlatformInfo->Name))
			{
				DeviceIDs.Add(DeviceID);
			}
		}
	}
	
	// finalize the sorted device id list (note: these will be sorted by platform@devicename, so each platforms' devices will be grouped together)
	Algo::StableSort(DeviceIDs);
	AllDeviceIDs.Reset();
	for (const FString& DeviceID : DeviceIDs)
	{
		AllDeviceIDs.Add(MakeShared<FString>(DeviceID));
	}

	OnDeviceListRefreshed();
}


void SCustomLaunchDeviceWidgetBase::OnSelectedPlatformChanged()
{
	// collect all device ids for the new platforms
	TArray<FString> ValidPlatformDevices;
	for (const FString& Platform : Platforms.Get())
	{
		const PlatformInfo::FTargetPlatformInfo* PlatformInfo = PlatformInfo::FindPlatformInfo(FName(Platform));
		if (PlatformInfo != nullptr)
		{
			TArray<TSharedPtr<ITargetDeviceProxy>> PlatformDeviceProxyList;
			GetDeviceProxyManager()->GetProxies(PlatformInfo->Name, false, PlatformDeviceProxyList);

			for (TSharedPtr<ITargetDeviceProxy> PlatformDeviceProxy : PlatformDeviceProxyList)
			{
				ValidPlatformDevices.Add(PlatformDeviceProxy->GetTargetDeviceId(NAME_None));
			}
		}
	}

	// remove any devices that belong to other platforms
	KnownDeviceIDs.Reset();
	TArray<FString> ValidSelectedDevices = SelectedDevices.Get();
	int32 InvalidCount = ValidSelectedDevices.RemoveAll( [this, &ValidPlatformDevices]( const FString& Device )
	{
		return !ValidPlatformDevices.ContainsByPredicate([this, &Device](const FString& ValidDeviceID) { return IsSameDevice(ValidDeviceID, Device); });
	});

	if (InvalidCount > 0)
	{
		OnSelectionChanged.ExecuteIfBound(ValidSelectedDevices);
	}

	// update the list
	RefreshDeviceList();
}


const TSharedRef<ITargetDeviceProxyManager> SCustomLaunchDeviceWidgetBase::GetDeviceProxyManager() const
{
	ITargetDeviceServicesModule& TargetDeviceServicesModule = FModuleManager::LoadModuleChecked<ITargetDeviceServicesModule>("TargetDeviceServices");
	return TargetDeviceServicesModule.GetDeviceProxyManager();
}


const PlatformInfo::FTargetPlatformInfo* SCustomLaunchDeviceWidgetBase::GetPlatformInfoForDeviceID( const FString& DeviceID ) const
{
	const TSharedPtr<ITargetDeviceProxy> DeviceProxy = GetDeviceProxyManager()->FindProxyDeviceForTargetDevice(DeviceID);
	if (DeviceProxy.IsValid())
	{
		return PlatformInfo::FindPlatformInfo(*DeviceProxy->GetTargetPlatformName(NAME_None));
	}

	FString PlatformName;
	if (DeviceID.Split(TEXT("@"), &PlatformName, nullptr))
	{
		return PlatformInfo::FindPlatformInfo(FName(*PlatformName));
	}

	return nullptr;
}


FText SCustomLaunchDeviceWidgetBase::GetDisplayNameForDevice( const TSharedPtr<FString>& DeviceID ) const
{
	const TSharedPtr<ITargetDeviceProxy> DeviceProxy = GetDeviceProxyManager()->FindProxyDeviceForTargetDevice(*DeviceID);
	if (DeviceProxy.IsValid())
	{
		return FText::FromString(DeviceProxy->GetName());
	}

	FString DeviceName;
	if (!DeviceID->Split(TEXT("@"), nullptr, &DeviceName))
	{
		DeviceName = *DeviceID;
	}

	return FText::FromString(DeviceName);
}


bool SCustomLaunchDeviceWidgetBase::IsSameDevice( const FString& ListedDeviceID, const FString& OtherDeviceID ) const
{
	if (ListedDeviceID == OtherDeviceID)
	{
		return true;
	}

	const TSharedPtr<ITargetDeviceProxy> DeviceProxy = GetDeviceProxyManager()->FindProxyDeviceForTargetDevice(ListedDeviceID);
	return DeviceProxy.IsValid() && DeviceProxy->HasDeviceId(OtherDeviceID);
}

