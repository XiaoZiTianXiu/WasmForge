// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "Delegates/IDelegateInstance.h"
#include "ToolsetCore/ToolsetRegistration.h"

class FExtender;
class FUICommandList;

namespace UE
{
namespace SequencerAnimTools
{



class FSequencerAnimToolsModule : public IModuleInterface
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	TSharedPtr<FUICommandList> CommandBindings;

	/** Registers USequencerAnimToolsEditorLibrary as a toolset (MCP tools). */
	TOptional<UE::Toolset::FToolsetRegistration> EditorLibraryToolsetRegistration;

	/** Curve editor tool extension registration. */
	FDelegateHandle TimePosingCurveEditorToolHandle;

	/** Curve editor toolbar menu extender registration (adds the Time Posing entry to the curve editor's tool menu). */
	FDelegateHandle TimePosingCurveEditorMenuExtenderHandle;

	/** OnRegisterDynamicExtensions binding (adds FTimePosingSequencerExtension to every Sequencer view model). */
	FDelegateHandle TimePosingViewModelExtensionHandle;

	/** ISequencerModule overlay-widget registration (adds STimePosingSequencerOverlay to every SSequencer). */
	FDelegateHandle TimePosingSequencerOverlayHandle;

	/** FSequencerSimpleViewExtender overlay-widget registration (adds STimePosingSequencerOverlay to SimpleView). */
	FDelegateHandle TimePosingSimpleViewOverlayHandle;

	/**
	 * ToolMenus startup callback that adds the Time Posing entry to the level viewport's Transform
	 * toolbar. Bound to this instance rather than as a static so ShutdownModule can withdraw it by
	 * pointer - the callback is usually still queued when the module unloads.
	 */
	void RegisterTimePosingMenus();

	//delegates
	void OnMotionTralOptionChanged(FName PropertyName);

};

} // namespace SequencerAnimTools
} // namespace UE
