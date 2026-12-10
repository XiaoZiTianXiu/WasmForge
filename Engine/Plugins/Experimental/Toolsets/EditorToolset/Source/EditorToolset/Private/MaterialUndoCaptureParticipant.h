// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ToolsetRegistry/UndoCaptureParticipant.h"

namespace UE::EditorToolset
{
	/**
	 * Keeps an open material editor's working copy out of undo captures and rebuilds it after a
	 * rollback.
	 *
	 * The material tools refresh an open editor after each edit, which rebuilds its working copy
	 * inside the tool call: a transient material that owns a UMaterialGraph (a UPreviewMaterial,
	 * or the wrapper a material function editor previews through), a transient duplicate of the
	 * function whose ParentFunction is the asset, and the graph itself, which is never saved.
	 */
	class FMaterialUndoCaptureParticipant final
		: public UE::ToolsetRegistry::IUndoCaptureParticipant
	{
	public:
		//~ Begin IUndoCaptureParticipant Interface.
		virtual bool IsDerivedEditorState(const UObject& Object) const override;
		virtual void PostRollback(TConstArrayView<UObject*> RestoredAssets) override;
		//~ End IUndoCaptureParticipant Interface.
	};
}
