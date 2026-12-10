// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SocialSettingsXbl.h"

USocialSettingsXbl::USocialSettingsXbl()
{
}

bool USocialSettingsXbl::ShouldApplyPlatformInvitePermissionsLive()
{
	const USocialSettingsXbl& SettingsCDO = *GetDefault<USocialSettingsXbl>();
	return SettingsCDO.bApplyPlatformInvitePermissionsLive;
}

bool USocialSettingsXbl::ShouldApplyPlatformInvitePermissionsCrossplay()
{
	const USocialSettingsXbl& SettingsCDO = *GetDefault<USocialSettingsXbl>();
	return SettingsCDO.bApplyPlatformInvitePermissionsCrossplay;
}