// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Features/IModularFeature.h"
#include "UObject/NameTypes.h"

#define UE_API TOOLSETREGISTRY_API

class UObject;

namespace UE::ToolsetRegistry
{
	/**
	 * Lets a toolset keep editor state it rebuilds from assets out of an undo capture, and
	 * rebuild that state once captured work is rolled back.
	 *
	 * A tool that refreshes an asset editor mid-call makes the editor rebuild its working state
	 * (a preview copy of the asset, a graph) inside the capture. Rolling that state back would
	 * destroy or rewind objects the editor is still showing, so its owner claims it here and
	 * rebuilds it from the restored asset instead.
	 *
	 * Register an implementation with IModularFeatures under ModularFeatureName. Called on the
	 * game thread only.
	 */
	class IUndoCaptureParticipant : public IModularFeature
	{
	public:
		UE_API static const FName ModularFeatureName;

		virtual ~IUndoCaptureParticipant() = default;

		/**
		 * Check whether an object is editor state derived from an asset, which a capture must
		 * neither record nor treat as created.
		 *
		 * @param Object Object about to be captured, or created while a capture was open.
		 * @return true to leave the object out of the capture.
		 */
		virtual bool IsDerivedEditorState(const UObject& Object) const = 0;

		/**
		 * Rebuild derived editor state after a rollback restored captured work.
		 *
		 * @param RestoredAssets Loaded assets the rolled-back work touched. Includes assets
		 *        whose records were skipped, so an asset here may be unchanged.
		 */
		virtual void PostRollback(TConstArrayView<UObject*> RestoredAssets) = 0;
	};

	/**
	 * Check whether any registered participant claims an object as derived editor state.
	 *
	 * @param Object Object about to be captured, or created while a capture was open.
	 * @return true if a participant claims it.
	 */
	UE_API bool IsDerivedEditorState(const UObject& Object);

	/**
	 * Tell every registered participant that a rollback restored captured work.
	 *
	 * @param RestoredAssets Loaded assets the rolled-back work touched. Nothing is called when
	 *        empty.
	 */
	UE_API void NotifyUndoCaptureRolledBack(TConstArrayView<UObject*> RestoredAssets);
}

#undef UE_API
