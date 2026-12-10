// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"

#include "DisplayClusterOperatorEditorSubsystem.generated.h"

#define UE_API DISPLAYCLUSTEROPERATOR_API

class ADisplayClusterRootActor;

/**
 * Script API for the In-Camera VFX panel (nDisplay Operator). The panel's main tab is the Light Card Editor.
 * The panel is editor UI: none of these functions records an undo transaction.
 * Failures raise (RuntimeError in Python).
 */
UCLASS(MinimalAPI)
class UDisplayClusterOperatorEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/** Opens (or focuses) the In-Camera VFX panel. If RootActor is set, the panel shows that stage (switching from the
	 *  current one); if it is null, the panel keeps its stage, or shows the level's first stage when it opens.
	 *  Raises if RootActor isn't a stage of the level being edited, or the editor has no UI. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void OpenOperatorPanel(ADisplayClusterRootActor* RootActor = nullptr);

	/** Closes the panel, which clears its stage. Does nothing if it is closed. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void CloseOperatorPanel();

	UFUNCTION(meta = (PythonCallable))
	UE_API bool IsOperatorPanelOpen();

	/** The stage the panel shows; null when the panel is closed or shows no stage. */
	UFUNCTION(meta = (PythonCallable))
	UE_API ADisplayClusterRootActor* GetOperatorRootActor();

	/** Ids accepted by OpenOperatorDrawer, e.g. "ColorGradingDrawer", "DisplayClusterDetailsDrawer". Empty while the panel is closed
	 *  (drawers register when it opens). */
	UFUNCTION(meta = (PythonCallable))
	UE_API TArray<FName> GetOperatorDrawerIds();

	/** Opens a drawer of the open panel; does nothing if that drawer is already open. Another open drawer closes.
	 *  The drawer opens on a later editor tick (a panel opened in the same frame opens it once it has been painted), so
	 *  wait for IsOperatorDrawerOpen to turn true.
	 *  Raises if the panel isn't open or DrawerId isn't one of GetOperatorDrawerIds. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void OpenOperatorDrawer(FName DrawerId);

	/** False when the panel is closed. */
	UFUNCTION(meta = (PythonCallable))
	UE_API bool IsOperatorDrawerOpen(FName DrawerId);

	/** Closes the open drawer of the panel, if any. */
	UFUNCTION(meta = (PythonCallable))
	UE_API void CloseOperatorDrawers();
};

#undef UE_API
