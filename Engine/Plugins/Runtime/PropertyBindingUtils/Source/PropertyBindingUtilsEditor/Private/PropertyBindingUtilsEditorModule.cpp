// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PropertyBindingUtilsEditorModule.h"

#define LOCTEXT_NAMESPACE "PropertyBindingUtilsEditor"

class FPropertyBindingUtilsEditorModule : public IPropertyBindingUtilsEditorModule
{
};

IMPLEMENT_MODULE(FPropertyBindingUtilsEditorModule, PropertyBindingUtilsEditor)

#undef LOCTEXT_NAMESPACE
