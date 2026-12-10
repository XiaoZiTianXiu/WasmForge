// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

#define UE_API DATASMITHCORE_API

class FArchive;
class IDatasmithScene;

class FDatasmithSceneXmlWriter
{
public:
	UE_API void Serialize( TSharedRef< IDatasmithScene > DatasmithScene, FArchive& Archive );
};

#undef UE_API
