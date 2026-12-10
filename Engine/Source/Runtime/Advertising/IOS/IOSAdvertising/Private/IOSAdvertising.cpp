// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IOSAdvertising.h"
#include "IOS/IOSAppDelegate.h"
#include "Modules/ModuleManager.h"
#include "IOS/IOSAsyncTask.h"
#include "IOS/IOSAppDelegate.h"

DEFINE_LOG_CATEGORY_STATIC( LogAdvertising, Display, All );

IMPLEMENT_MODULE( FIOSAdvertisingProvider, IOSAdvertising );
