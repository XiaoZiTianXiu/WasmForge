// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EmptyTestSuiteModule.h"

#define LOCTEXT_NAMESPACE "GameplayBehaviorsTestSuite"

class FGameplayBehaviorsTestSuiteModule : public IGameplayBehaviorsTestSuiteModule
{
};

IMPLEMENT_MODULE(FGameplayBehaviorsTestSuiteModule, GameplayBehaviorsTestSuiteModule)

#undef LOCTEXT_NAMESPACE
