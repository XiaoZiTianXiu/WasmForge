// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Misc/Guid.h"

struct METAHUMANCHARACTER_API FMetaHumanCharacterCustomVersion
{
	enum Type : int32
	{
		// Before any version changes
		CharcterBase = 0,
		// High res body textures serialized to character
		BodyTexturesSerialized,
		// Body target pose states serialized to character
		BodyTargetPoseStatesSerialized,
		// Face model coefficients at target pose serialized to character
		FaceModelCoefficientsAtTargetPoseSerialized,

		// -----<new versions can be added above this line>-------------------------------------------------
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	static const FGuid GUID;

private:

	FMetaHumanCharacterCustomVersion() = default;
};