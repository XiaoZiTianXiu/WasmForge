// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/AssetUserData/ProvenanceAssetUserData.h"

bool UProvenanceAssetUserData::IsEditorOnly() const
{
	// Provenance is authoring data: it is read when inspecting or exporting an asset, both of which only happen in the
	// editor. Saying so here keeps the blobs out of cooked packages, because the arrays that hold asset user data are
	// regular properties that would otherwise cook.
	return true;
}
