// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/IDelegateInstance.h"
#include "Modules/ModuleInterface.h"
#include "Share/DoodleEditorShareTargetHandle.h"
#include "Templates/SharedPointer.h"

class IConsoleObject;

namespace UE::Doodle
{

class FEditorViewportIntegration;
class SEditorOverlay;

class FEditorModule : public IModuleInterface
{
public:
    //~ Begin IModuleInterface
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;
    //~ End IModuleInterface

    TSharedPtr<FEditorViewportIntegration> GetEditorViewportIntegration() const
    {
        return EditorViewportIntegration;
    }

    /** Opens the debug canvas tab, or brings it to the front if it is open */
    void OpenDebugCanvasTab();

    /** Returns the overlay in the debug canvas tab, or null if the tab is not open */
    TSharedPtr<SEditorOverlay> FindDebugCanvasOverlay() const;

private:
    void OnEditorPreExit();

    void RegisterConsoleCommands();
    void UnregisterConsoleCommands();

    void RegisterDebugCanvasTab();
    void UnregisterDebugCanvasTab();

    void RegisterEditorStateTypes();
    void UnregisterEditorStateTypes();

    void RegisterShareTargets();
    void UnregisterShareTargets();

    void RegisterModes();
    void UnregisterModes();

    void RegisterWorldBookmarkColumn();
    void UnregisterWorldBookmarkColumn();

    /** Handles integrating the doodle editor overlay in editor viewports */
    TSharedPtr<FEditorViewportIntegration> EditorViewportIntegration;

    /**
     * Handles to the share targets this module registered.
     * The registry outlives the module, so these have to be withdrawn on shutdown or a reload registers them twice.
     */
    TArray<FShareTargetHandle> ShareTargetHandles;

    /** Registered console commands */
    TArray<IConsoleObject*> ConsoleCommands;

    /** Handle to when the editor is initialized */
    FDelegateHandle EditorInitializedHandle;

    /** Handle to when the editor is about to exit */
    FDelegateHandle EditorPreExitHandle;

    /** Determines whether the Level Editor State Types are registered */
    bool bEditorStateTypesRegistered = false;

    /** Determines whether the World Bookmark browser column is registered */
    bool bWorldBookmarkColumnRegistered = false;
};

} // UE::Doodle
