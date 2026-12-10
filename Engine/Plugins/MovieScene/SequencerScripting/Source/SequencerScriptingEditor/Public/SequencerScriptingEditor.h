// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"
#include "Modules/ModuleInterface.h"
#include "ToolsetCore/ToolsetRegistration.h"

class FSequencerScriptingEditorModule : public IModuleInterface
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	TOptional<UE::Toolset::FToolsetRegistration> SequencerToolsRegistration;

	// The SequencerScripting extension library toolsets are registered here rather than by the runtime
	// module: they have no AIRuntimeCallable tools, so registering them in a cooked game fails on a
	// manifest that is never baked.
	TOptional<UE::Toolset::FToolsetRegistration> ConditionToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> EventTrackToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> FolderToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> TrackToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> PropertyTrackToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> BindingTagToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> SectionToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> SectionEasingToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> SequenceToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> BindingToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> FloatVectorTrackToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> DoubleVectorTrackToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> TimeWarpToolsetRegistration;
};
