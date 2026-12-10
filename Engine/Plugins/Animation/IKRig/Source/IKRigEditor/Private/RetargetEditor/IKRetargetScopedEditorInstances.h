// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetOps.h"

namespace UE::IKRigEditor::Private
{
	// Initializing a processor points every op of the asset, and the op's settings, at the processor's copy of it, which the Retarget Editor
	// reads for its profiling display, and gives the op's settings the skeletons of the meshes it was initialized with, which the bone
	// selectors in the details panel read. A processor that is gone when the call returns has to put both back, or an open Retarget Editor
	// would read ops that no longer exist and offer the bones of meshes it is not showing.
	class FScopedEditorInstancePointers
	{
	public:
		explicit FScopedEditorInstancePointers(const UIKRetargeter& InRetargeter)
		{
			for (const FInstancedStruct& OpStruct : InRetargeter.GetRetargetOps())
			{
				if (const FIKRetargetOpBase* AssetOp = OpStruct.GetPtr<FIKRetargetOpBase>())
				{
					const FIKRetargetOpSettingsBase* Settings = AssetOp->GetSettingsConst();
					SavedPointers.Add({ AssetOp, AssetOp->EditorInstance, Settings->EditorInstance, Settings->SourceSkeletonAsset, Settings->TargetSkeletonAsset });
				}
			}
		}

		// For a holder that outlives changes to the retargeter (the async batch, which runs over several frames), called before InProcessorOps,
		// the ops of the processor it saved the pointers for, go away. Only the retargeter's current ops that still point into InProcessorOps
		// are touched, since another processor (the Retarget Editor's, re-initialized after an edit) may have pointed the others at its own
		// copies: an op saved by this holder gets its saved pointers back, and one it did not save (the op stack changed) is cleared. The
		// saved pointers are then dropped, so the destructor touches nothing (a saved op may no longer be the retargeter's).
		void RestoreOpsPointingInto(const UIKRetargeter& InRetargeter, TConstArrayView<FInstancedStruct> InProcessorOps)
		{
			for (const FInstancedStruct& OpStruct : InRetargeter.GetRetargetOps())
			{
				const FIKRetargetOpBase* AssetOp = OpStruct.GetPtr<FIKRetargetOpBase>();
				if (!AssetOp || !AssetOp->EditorInstance)
				{
					continue;
				}
				const bool bPointsIntoProcessor = InProcessorOps.ContainsByPredicate([AssetOp](const FInstancedStruct& InProcessorOp)
				{
					return InProcessorOp.GetPtr<FIKRetargetOpBase>() == AssetOp->EditorInstance;
				});
				if (!bPointsIntoProcessor)
				{
					continue;
				}
				if (const FSavedPointers* Saved = SavedPointers.FindByPredicate([AssetOp](const FSavedPointers& InSaved) { return InSaved.AssetOp == AssetOp; }))
				{
					Restore(*Saved);
				}
				else
				{
					AssetOp->EditorInstance = nullptr;
					AssetOp->GetSettingsConst()->EditorInstance = nullptr;
				}
			}
			SavedPointers.Reset();
		}

		// Drops the saved pointers without putting them back (when the retargeter they were saved from is gone).
		void Forget()
		{
			SavedPointers.Reset();
		}

		~FScopedEditorInstancePointers()
		{
			for (const FSavedPointers& Saved : SavedPointers)
			{
				Restore(Saved);
			}
		}

	private:
		struct FSavedPointers
		{
			const FIKRetargetOpBase* AssetOp;
			FIKRetargetOpBase* OpInstance;
			FIKRetargetOpSettingsBase* SettingsInstance;
			const USkeleton* SourceSkeleton;
			const USkeleton* TargetSkeleton;
		};

		static void Restore(const FSavedPointers& InSaved)
		{
			InSaved.AssetOp->EditorInstance = InSaved.OpInstance;
			InSaved.AssetOp->GetSettingsConst()->EditorInstance = InSaved.SettingsInstance;
			// the same call the processor makes, so settings that pass the skeletons on (to their chains, for example) are put back too
			const_cast<FIKRetargetOpSettingsBase*>(InSaved.AssetOp->GetSettingsConst())->AssignSkeletonAssets(InSaved.SourceSkeleton, InSaved.TargetSkeleton);
		}
		TArray<FSavedPointers> SavedPointers;
	};
}
