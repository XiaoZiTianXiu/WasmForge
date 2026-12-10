// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ToolsetRegistry/UndoCaptureParticipant.h"

namespace UE::EditorToolset
{
	/**
	 * Recompiles Blueprints after a rollback restored their captured state.
	 *
	 * A rollback deserializes the captured objects: a Blueprint's component templates, its
	 * variables, its graphs. The generated class, and the instances built from it, are derived
	 * from that data when the Blueprint compiles, so without a compile they keep showing the work
	 * that was rolled back.
	 */
	class FBlueprintUndoCaptureParticipant final
		: public UE::ToolsetRegistry::IUndoCaptureParticipant
	{
	public:
		//~ Begin IUndoCaptureParticipant Interface.
		virtual bool IsDerivedEditorState(const UObject& Object) const override;
		virtual void PostRollback(TConstArrayView<UObject*> RestoredAssets) override;
		//~ End IUndoCaptureParticipant Interface.
	};
}
