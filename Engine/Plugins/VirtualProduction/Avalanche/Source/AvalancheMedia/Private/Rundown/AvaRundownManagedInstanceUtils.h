// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/StrongObjectPtr.h"

class UPackage;
class UWorld;
struct FSoftObjectPath;

/** Common utility functions for implementing Managed Instance. */ 
class FAvaRundownManagedInstanceUtils
{
public:
	static UPackage* MakeManagedInstancePackage(const FSoftObjectPath& InAssetPath);
	static void PreventWorldFromBeingSeenAsLeakingByLevelEditor(UWorld* InWorld);
};