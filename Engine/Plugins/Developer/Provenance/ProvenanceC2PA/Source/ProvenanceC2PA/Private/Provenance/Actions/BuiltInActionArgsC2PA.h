// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/StringView.h"
#include "Containers/UnrealString.h"

namespace UE::ProvenanceC2PA::BuiltInActions
{
/** What a caller states about one built-in action beyond its source type. Fields left unset are not written. @see ActionMetaData::FActionContent */
struct FBuiltInActionArgs
{
	/** The ingredients the action acted on, by the label they were added to the builder under. */
	TConstArrayView<FString> IngredientIds;

	/** The label of the AI disclosure assertion describing the action, or empty when none does. */
	FStringView AiDisclosureLabel;

	/** The labels of the external references holding the action's sensitive custom data. */
	TConstArrayView<FString> SensitiveDataLabels;
};
}
