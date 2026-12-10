// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chooser.h"
#include "UAFAnimChooser.generated.h"

/**
* UAF specific subclass of chooser table, for selecting assets which can generate anim graphs
*/
UCLASS()
class UUAFAnimChooserTable : public UChooserTable
{
	GENERATED_UCLASS_BODY()
public:
	UUAFAnimChooserTable() {}

	virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;

	// UAF chooser tables build their Parameters from their own UAF shared variables (see
	// FUAFAnimationChooserInitializer), so inheriting a signature from a shared UChooserSignature asset
	// doesn't apply here.  This hides the Signature picker and ignores any Signature that is set.
	virtual bool SupportsSignatureAsset() const override { return false; }
};
