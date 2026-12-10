// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PropertyBindingUtilsTestSuiteModule.h"

#define LOCTEXT_NAMESPACE "PropertyBindingUtilsTestSuite"

class FPropertyBindingUtilsTestSuiteModule : public IPropertyBindingUtilsTestSuiteModule
{
};

IMPLEMENT_MODULE(FPropertyBindingUtilsTestSuiteModule, PropertyBindingUtilsTestSuite)

#undef LOCTEXT_NAMESPACE
