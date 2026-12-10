// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SmartObjectsTestSuiteModule.h"

#define LOCTEXT_NAMESPACE "SmartObjectsTestSuite"

class FSmartObjectsTestSuiteModule : public ISmartObjectsTestSuiteModule
{
};

IMPLEMENT_MODULE(FSmartObjectsTestSuiteModule, SmartObjectsTestSuite)

#undef LOCTEXT_NAMESPACE
