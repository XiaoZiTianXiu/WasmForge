// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Settings/SoundDashboardSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SoundDashboardSettings)

#if WITH_EDITOR

FSoundDashboardSettings::FOnReadSoundDashboardSettings FSoundDashboardSettings::OnReadSettings;
FSoundDashboardSettings::FOnWriteSoundDashboardSettings FSoundDashboardSettings::OnWriteSettings;
FSoundDashboardSettings::FOnRequestReadSoundDashboardSettings FSoundDashboardSettings::OnRequestReadSettings;
FSoundDashboardSettings::FOnRequestWriteSoundDashboardSettings FSoundDashboardSettings::OnRequestWriteSettings;

#endif // WITH_EDITOR
