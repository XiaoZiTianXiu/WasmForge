// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class UObject;


bool CompareNames(const TSharedPtr<FString>& sp1, const TSharedPtr<FString>& sp2);

void ConditionalPostLoadReference(UObject& Object);
