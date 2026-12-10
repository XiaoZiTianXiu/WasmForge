// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "SubtitlesSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SubtitlesSettings)

#define LOCTEXT_NAMESPACE "SubtitlesSettings"

USubtitlesSettings::USubtitlesSettings()
{
	WidgetToUseAsSubclass = SubtitleWidgetToUse.Get();
	DefaultWidgetToUseAsSubclass = SubtitleWidgetToUseDefault.Get();
}

#undef LOCTEXT_NAMESPACE
