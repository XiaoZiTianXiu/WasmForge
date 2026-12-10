// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KismetPins/SGraphPinVector.h"

TAutoConsoleVariable<bool> CVarGraphEditorLUFViewVector(
	TEXT("GraphEditor.LUFView.Vector"),
	false,
	TEXT("Enable LUF view mode for FVector graph pins when the global coordinate system is LUF."),
	ECVF_Default);

TAutoConsoleVariable<bool> CVarGraphEditorLUFViewRotator(
	TEXT("GraphEditor.LUFView.Rotator"),
	false,
	TEXT("Enable LUF view mode for FRotator graph pins when the global coordinate system is LUF."),
	ECVF_Default);
