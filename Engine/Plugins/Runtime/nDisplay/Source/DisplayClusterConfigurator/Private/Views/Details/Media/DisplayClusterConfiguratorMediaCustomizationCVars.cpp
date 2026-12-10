// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Views/Details/Media/DisplayClusterConfiguratorMediaCustomizationCVars.h"


TAutoConsoleVariable<bool> CVarMediaAutoInitializationEnabled(
	TEXT("nDisplay.Media.MediaAutoInitialization"),
	true,
	TEXT("nDisplay tiled media auto-configuration\n")
	TEXT("0 : Disabled\n")
	TEXT("1 : Enabled\n"),
	ECVF_Default
);
