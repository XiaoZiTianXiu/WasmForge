// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTestSuiteModule.h"

#define LOCTEXT_NAMESPACE "StateTreeTestSuite"

class FStateTreeTestSuiteModule : public IStateTreeTestSuiteModule
{
};

IMPLEMENT_MODULE(FStateTreeTestSuiteModule, StateTreeTestSuite)

#undef LOCTEXT_NAMESPACE
