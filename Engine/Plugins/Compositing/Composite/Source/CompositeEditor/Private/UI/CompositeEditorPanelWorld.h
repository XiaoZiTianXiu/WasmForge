// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UWorld;
class ACompositeActor;

/** Helpers deciding which world the Composure panel targets, and how selection maps across the PIE boundary. */
namespace CompositeEditorPanelWorld
{
	/** Reads the console variable (Composite.Editor.ReflectPIEWorld); true by default. */
	bool IsReflectPIEWorldEnabled();

	/** The authoring world (editor world context). Spawn/author paths must use this, never the resolver. */
	UWorld* GetEditorWorld();

	/** The world the panel should currently display/edit: PIE world when the opt-in is enabled and PIE is active, else editor world. */
	UWorld* ResolvePanelWorld();

	/** Remaps each actor to its counterpart in the world being transitioned into (PIE when bToPIE, else editor), keeping only valid ACompositeActors. */
	TArray<TWeakObjectPtr<ACompositeActor>> RemapCompositeActors(const TArray<ACompositeActor*>& InActors, bool bToPIE);
}
