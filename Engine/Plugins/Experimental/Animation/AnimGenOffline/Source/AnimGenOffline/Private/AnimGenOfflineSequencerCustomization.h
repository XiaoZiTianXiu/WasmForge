// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/UnrealString.h"

class ISequencer;
class ISequencerCustomization;
enum class ESequencerPasteSupport : uint8;

namespace UE::AnimGenOffline
{
	/** Preserves native object paste while excluding decoration paste for generator channel keys. */
	ESequencerPasteSupport GetAnimGenOfflinePasteSupport(ISequencer& Sequencer, const FString& ClipboardText);
	/** Creates the additional customization owned by the Level Sequence editor. */
	[[nodiscard]] ISequencerCustomization* CreateAnimGenOfflineSequencerCustomization();
}
