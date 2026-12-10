// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "CoreMinimal.h"
#include "Framework/PropertyViewer/PropertyPath.h"

namespace UE::PropertyViewer
{

/** */
class INotifyHook
{
public:
	virtual void OnPreValueChange(const FPropertyPath& Path) = 0;
	virtual void OnPostValueChange(const FPropertyPath& Path) = 0;
};

} //namespace
