// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

namespace UE::AssetProvenance
{
class IProvenanceStandard;

struct FProvenanceStandardRef
{
	/** The ID that the standard was registered with in IAssetProvenanceModule */
	FName Identifier;
	
	/** The standard's API. */
	TSharedRef<IProvenanceStandard> Standard;

	explicit FProvenanceStandardRef(FName InIdentifier, const TSharedRef<IProvenanceStandard>& InStandard)
		: Identifier(InIdentifier), Standard(InStandard)
	{}
};
}
