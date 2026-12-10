// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Templates/SharedPointer.h"

struct FDatasmithImportContext;
class IDatasmithLevelVariantSetsElement;
class ULevelVariantSets;

class FDatasmithLevelVariantSetsImporter
{
public:
	static ULevelVariantSets* ImportLevelVariantSets(const TSharedRef<IDatasmithLevelVariantSetsElement>& LevelVariantSets, FDatasmithImportContext& InImportContext, ULevelVariantSets* ExistingLevelVariantSets);
};
