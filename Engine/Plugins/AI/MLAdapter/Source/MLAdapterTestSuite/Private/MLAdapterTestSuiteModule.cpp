// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MLAdapterTestSuiteModule.h"

#define LOCTEXT_NAMESPACE "MLAdapterTestSuite"

class FMLAdapterTestSuiteModule : public IMLAdapterTestSuiteModule
{
};

IMPLEMENT_MODULE(FMLAdapterTestSuiteModule, MLAdapterTestSuite)

#undef LOCTEXT_NAMESPACE
