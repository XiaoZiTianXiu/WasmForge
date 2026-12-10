// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Misc/CoreMiscDefines.h"
#include "Provenance/Data/History/ActionIndexC2PA.h"
#include "Provenance/Data/Sensitive/SensitiveDataHandle.h"

namespace UE::ProvenanceC2PA
{
/** The prompt of an AI action in a working History, which may be sensitive. @see SensitiveItemUtils::Walk */
struct FSensitiveItem_PromptC2PA
{
	FActionIndexC2PA ActionIndex;

	/** The prompt's text. */
	FString Text;

	/** Marked sensitive when recording, or made sensitive by the project settings. */
	bool bIsSensitive = false;

	/** Names the value from collecting until signing. */
	AssetProvenance::FSensitiveDataHandle Handle;
};
}
