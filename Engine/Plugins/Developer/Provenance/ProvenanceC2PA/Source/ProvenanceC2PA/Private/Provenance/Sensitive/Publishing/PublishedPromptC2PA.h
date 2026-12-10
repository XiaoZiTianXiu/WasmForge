// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

namespace UE::ProvenanceC2PA
{
/** How the manifest states one action's prompt. Exactly one of the two is set. */
struct FPublishedPromptC2PA
{
	/** Written into the manifest as a resource. Empty for a sensitive prompt. */
	FString Text;

	/** The label of the external reference holding a sensitive prompt. Empty when Text is written. */
	FString ReferenceLabel;
};
}
