// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/IConsoleManager.h"

namespace UE::Sequencer
{
	/** If enabled, upon saving a sequence, disables the auto thumbnail generation. */
	extern TAutoConsoleVariable<bool> CVarDisableSaveAutoThumbnail;

	/** Whether to enable the feature that, upon saving a sequence, tries to find a suitable frame, scrubs to it, renders a thumbnail, and saves it as thumbnail. */
	extern TAutoConsoleVariable<bool> CVarEnableRelevantThumbnails;
}
