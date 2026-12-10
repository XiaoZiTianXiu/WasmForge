// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConsoleVariables.h"

namespace UE::Sequencer
{
	TAutoConsoleVariable<bool> CVarDisableSaveAutoThumbnail(
		TEXT("Sequencer.DisableSaveAutoThumbnail"),
		false,
		TEXT("If enabled, upon saving a sequence, disables the auto thumbnail generation.")
	);
	TAutoConsoleVariable<bool> CVarEnableRelevantThumbnails(
		TEXT("Sequencer.EnableRelevantThumbnails"),
		true,
		TEXT("If enabled, upon saving a sequence, tries to find a suitable frame, scrubs to it, renders a thumbnail, and saves it as thumbnail.")
	);
}