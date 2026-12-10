// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaViewportDataActor.h"

AAvaViewportDataActor::AAvaViewportDataActor()
{
	ViewportData.PostProcessInfo.Type = EAvaViewportPostProcessType::None;
	ViewportData.PostProcessInfo.Opacity = 1.f;
	ViewportData.VirtualSize = FIntPoint::ZeroValue;
	ViewportData.VirtualSizeAspectRatioState = EAvaViewportVirtualSizeAspectRatioState::LockedToCamera;
}
