// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class AActor;
struct FDatasmithImportContext;
class IDatasmithLandscapeElement;

enum class EDatasmithImportActorPolicy : uint8;

class FDatasmithLandscapeImporter
{
public:
	static AActor* ImportLandscapeActor( const TSharedRef< IDatasmithLandscapeElement >& LandscapeActorElement, FDatasmithImportContext& ImportContext, EDatasmithImportActorPolicy ImportActorPolicy );
};
