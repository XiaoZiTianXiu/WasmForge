// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Provenance/Data/Generic/BaseActionData.h"
#include "Sensitivity/Data/SensitiveURL.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/NameTypes.h"

namespace UE::AssetProvenance
{
/**
 * What an action Unreal recorded can say about itself, on top of what any action can.
 *
 * Everything here reaches a manifest under Unreal's own namespaced keys, which is why it is separate: a manifest
 * written by anything else carries none of it, and asking would always answer empty. Everything Unreal writes is one of
 * these - the builders collect into it, and only IUnrealManifestReader hands one back.
 */
struct FUnrealActionData : FBaseActionData
{
	/**
	 * Unreal defined tags for this action.
	 * It has no direct meaning to the provenance protocol and used only by Unreal.
	 */
	TArray<FName> Tags;

	/**
	 * Unreal defined custom data attached to the action.
	 * It has no direct meaning to the provenance protocol and used only by Unreal.
	 * You can use this to describe what operation was performed by your tool.
	 *
	 * Keys are matched without regard to case, so two identifiers differing only in case are one entry.
	 * @see UnrealActionDataUtils::AddCustomData, which is how to add one.
	 */
	TMap<FString, FInstancedStruct> CustomData;

	/**
	 * Custom data a signed manifest withheld because it is sensitive; absent from CustomData.
	 * Key: the identifier given when recording, or the struct's name if none was given. Value: pass to ISensitiveDataRetriever::GetCustomData.
	 * @see IActionMetaDataBuilder::AddSensitiveCustomData
	 */
	TMap<FString, Sensitivity::FSensitiveURL> SensitiveCustomDataUrls;
};
}
