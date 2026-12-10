// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "SubmitToolCommandList.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"

class FSubmitToolMenu
{
public:
	static void FillMainMenuEntries(FMenuBuilder& MenuBuilder);

#if !UE_BUILD_SHIPPING
	static void FillDebugMenuEntries(FMenuBuilder& MenuBuilder);
#endif
};
