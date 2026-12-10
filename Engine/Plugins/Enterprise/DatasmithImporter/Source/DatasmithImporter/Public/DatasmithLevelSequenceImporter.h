// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Templates/SharedPointer.h"

struct FDatasmithImportContext;
class IDatasmithLevelSequenceElement;
class ULevelSequence;

class FDatasmithLevelSequenceImporter
{
public:
	static ULevelSequence* ImportLevelSequence(const TSharedRef<IDatasmithLevelSequenceElement>& LevelSequenceElement, FDatasmithImportContext& InImportContext, ULevelSequence* ExistingLevelSequence);

	// Checks if we parsed and created all necessary ULevelSequence assets that need to be used as subsequences
	// by the IDatasmithSubsequenceAnimationElements contained in LevelSequenceElement
	static bool CanImportLevelSequence(const TSharedRef<IDatasmithLevelSequenceElement>& LevelSequenceElement, const FDatasmithImportContext& InImportContext);
};
