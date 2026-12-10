// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "IDatasmithSceneElements.h"
#include "Templates/SharedPointer.h"

class IDatasmithElement;
class IDatasmithScene;


DATASMITHCORE_API const TCHAR* GetElementTypeName(const IDatasmithElement* Element);

DATASMITHCORE_API void DumpDatasmithScene(const TSharedRef<IDatasmithScene>& Scene, const TCHAR* BaseName);
