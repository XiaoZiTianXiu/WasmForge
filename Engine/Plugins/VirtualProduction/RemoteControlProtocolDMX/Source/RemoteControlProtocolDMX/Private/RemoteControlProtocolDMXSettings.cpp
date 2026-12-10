// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RemoteControlProtocolDMXSettings.h"

PRAGMA_DISABLE_DEPRECATION_WARNINGS
FSimpleMulticastDelegate URemoteControlProtocolDMXSettings::OnRemoteControlProtocolDMXSettingsChangedDelegate_DEPRECATED;

FGuid URemoteControlProtocolDMXSettings::GetOrCreateDefaultInputPortId()
{
	// DEPRECATED 5.5

	return FGuid();
}

FSimpleMulticastDelegate& URemoteControlProtocolDMXSettings::GetOnRemoteControlProtocolDMXSettingsChanged()
{
	return OnRemoteControlProtocolDMXSettingsChangedDelegate_DEPRECATED;
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS
