// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

// Custom serialization version for Texture Graph asset config
struct FTG_CustomVersion
{
	enum Type
	{
		// Before any version changes were made
		BeforeCustomVersionWasAdded = 0,

		// Added TexturePath to FTG_Texture
		TGTextureAddedTexturePath,

		// Added BaseOutputSettings to TG_Expression
		TGExpressionAddedBaseOutputSettings,

		// Added bSRGB to FTG_TextureDescriptor
		TGTextureDescAdded_bSRGB,

		// -----<new versions can be added above this line>-------------------------------------------------
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	// The GUID for this custom version number
	const static FGuid GUID;

private:
	FTG_CustomVersion() {}
};
