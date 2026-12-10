// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassAITestSuiteModule.h"

#define LOCTEXT_NAMESPACE "MassAITestSuite"

class FMassAITestSuiteModule : public IMassAITestSuiteModule
{
};

IMPLEMENT_MODULE(FMassAITestSuiteModule, MassAITestSuite)

#undef LOCTEXT_NAMESPACE
