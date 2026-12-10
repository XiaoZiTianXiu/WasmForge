// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Guid.h"

struct FAvaSequenceVersion
{
private:
	FAvaSequenceVersion() = delete;

public:
	enum Type : uint8
	{
		PreVersioning = 0,

		/** Moved to become child class of ULevelSequence */
		LevelSequence, 

		/** Introduced Time Constraint Option to FAvaSequenceTime */
		SequenceTimeConstraintOption,

		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	const static FGuid GUID;
};
