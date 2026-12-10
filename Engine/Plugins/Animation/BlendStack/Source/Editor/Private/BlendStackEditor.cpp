// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlendStackEditor.h"
#include "Modules/ModuleManager.h"


DEFINE_LOG_CATEGORY(LogBlendStackEditor);

#define LOCTEXT_NAMESPACE "BlendStackEditorModule"

namespace UE::BlendStack
{

//////////////////////////////////////////////////////////////////////////
// Blend Stack Editor Module
class FEditorModule : public IBlendStackEditorModuleInterface
{
public:
	void StartupModule() override;
	void ShutdownModule() override;
};

void FEditorModule::StartupModule()
{
}

void FEditorModule::ShutdownModule()
{

}


} // namespace UE::BlendStack

IMPLEMENT_MODULE(UE::BlendStack::FEditorModule, BlendStackEditor);

#undef LOCTEXT_NAMESPACE
