// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"

// The module only holds agent skills (MutableAgentSkills.h), which the toolset registry discovers by class. The tools
// they teach are UCustomizableObjectScriptingSubsystem's, in the CustomizableObjectEditor module.
IMPLEMENT_MODULE(FDefaultModuleImpl, MutableAgentSkills)
