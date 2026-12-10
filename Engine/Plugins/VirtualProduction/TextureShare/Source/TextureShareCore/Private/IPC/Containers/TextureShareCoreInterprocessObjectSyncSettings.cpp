// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IPC/Containers/TextureShareCoreInterprocessObjectSyncSettings.h"

//////////////////////////////////////////////////////////////////////////////////////////////
// FTextureShareCoreInterprocessObjectSyncSettings
//////////////////////////////////////////////////////////////////////////////////////////////
void FTextureShareCoreInterprocessObjectSyncSettings::UpdateInterprocessObjectSyncSettings(const FTextureShareCoreObjectDesc& InObjectDesc, const FTextureShareCoreSyncSettings& InSyncSettings)
{
	// Update process name rules
	AllowedProcessNames.Initialize(InSyncSettings.FrameConnectionSettings.AllowedProcessNames);
	BannedProcessNames.Initialize(InSyncSettings.FrameConnectionSettings.BannedProcessNames);

	// Update dead timeout value for local process
	ProcessLostStatusTimeOut = InSyncSettings.TimeoutSettings.ProcessLostStatusTimeOut;

	// Update sync settings for object desc
	Data = InObjectDesc.Sync.SyncStepSettings;
}

void FTextureShareCoreInterprocessObjectSyncSettings::Release()
{
	FPlatformMemory::Memset(&Data, 0, sizeof(Data));

	ProcessLostStatusTimeOut = 0;
}
