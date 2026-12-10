// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "ScreenReaderLog.h"
#include "Modules/ModuleManager.h"

static_assert(WITH_ACCESSIBILITY, "Trying to use the screen reader plugin with accessibility disabled. Accessibility must be enabled to use this plugin. Either enable accessibility or disable the plugin.");

IMPLEMENT_MODULE(FDefaultModuleImpl, ScreenReader);

DEFINE_LOG_CATEGORY(LogScreenReader);
DEFINE_LOG_CATEGORY(LogScreenReaderInput);
DEFINE_LOG_CATEGORY(LogScreenReaderAnnouncement);
DEFINE_LOG_CATEGORY(LogScreenReaderNavigation);
DEFINE_LOG_CATEGORY(LogScreenReaderAction);

