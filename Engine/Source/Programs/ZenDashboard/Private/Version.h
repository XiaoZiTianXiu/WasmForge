// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// See https://semver.org/

#define ZEN_DASHBOARD_VERSION_MAJOR 1
#define ZEN_DASHBOARD_VERSION_MINOR 0
#define ZEN_DASHBOARD_VERSION_PATCH 0

#define ZEN_DASHBOARD_VERSION_STRING "1.00"

#ifdef ZEN_DASHBOARD_VERSION_ID_STRING
#define ZEN_DASHBOARD_VERSION_STRING_EX "v" ZEN_DASHBOARD_VERSION_STRING "-" ZEN_DASHBOARD_VERSION_ID_STRING
#else
#define ZEN_DASHBOARD_VERSION_STRING_EX "v" ZEN_DASHBOARD_VERSION_STRING
#endif
