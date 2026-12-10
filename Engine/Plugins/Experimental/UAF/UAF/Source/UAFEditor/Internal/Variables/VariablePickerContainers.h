// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetRegistry/AssetData.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Internationalization/Text.h"
#include "StructUtils/PropertyBag.h"
#include "Templates/UniquePtr.h"
#include "UObject/SoftObjectPath.h"

namespace UE::UAF::Editor
{

struct FVariablePickerArgs;

// Pickable variables that share an owner: an asset, or a native shared variables struct.
struct FVariablePickerContainer
{
	FVariablePickerContainer(const FText& InDisplayName, const FText& InTooltipText, const FSoftObjectPath& InOwnerPath, const FAssetData& InAssetData,
		TConstArrayView<FPropertyBagPropertyDesc> InPropertyDescs);

	FText DisplayName;
	FText TooltipText;

	// Object that references to these variables point at.
	FSoftObjectPath OwnerPath;

	// Unset when the owner is a native shared variables struct.
	FAssetData AssetData;

	TUniquePtr<FInstancedPropertyBag> PropertyBag;
};

// Gathers the variables that InArgs lets a picker offer, grouped by owner.
[[nodiscard]] UAFEDITOR_API TArray<FVariablePickerContainer> GatherVariablePickerContainers(const FVariablePickerArgs& InArgs);

}
