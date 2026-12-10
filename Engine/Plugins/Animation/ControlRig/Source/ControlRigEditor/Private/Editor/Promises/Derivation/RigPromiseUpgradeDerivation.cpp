// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Editor/Promises/Derivation/RigPromiseUpgradeDerivation.h"

#include "Animation/Skeleton.h"
#include "AnimationDataSource.h"
#include "ControlRig.h"
#include "ControlRigEditorAsset.h"
#include "Editor/Promises/Derivation/RigPromiseDerivation.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AssertionMacros.h"
#include "Misc/EnumClassFlags.h"
#include "Promises/RigPromiseStore.h"
#include "RigVMEditorAsset.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"
#include "UObject/ICookInfo.h"
#include "UObject/Object.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Units/RigUnitContext.h"

namespace UE::ControlRigEditor::Promises
{
	FRigPromiseUpgradeDerivation::FRigPromiseUpgradeDerivation(IControlRigEditorAssetInterface& InAsset)
		: Asset(InAsset)
	{
	}

	void FRigPromiseUpgradeDerivation::Compute()
	{
		const FRigVMEditorAssetInterfacePtr RigVMAsset = Asset.GetRigVMAssetInterface();
		UObject* const EditorAssetObject = RigVMAsset.GetObject();
		URigHierarchy* const AssetHierarchy = Asset.GetHierarchy();
		if (!EditorAssetObject || !AssetHierarchy)
		{
			return;
		}

		FRigPromiseStore& PromiseStore = Asset.GetHierarchySettings().PromiseStore;

		const bool bStoreWasInitialized = EnumHasAnyFlags(PromiseStore.GetFlags(), ERigPromiseStoreFlags::CRP_Initialized);
		if (!ensureMsgf(
			!bStoreWasInitialized,
			TEXT("%s already stores derived promises. Upgrading it would reset changes. Skipping the call."),
			*EditorAssetObject->GetPathName()))
		{
			return;
		}

		UControlRig* const ConstructedRig = Asset.CreateControlRig();
		if (!ConstructedRig)
		{
			return;
		}

		USkeletalMesh* PreviewMesh = nullptr;
		{
			// Load the preview mesh as editor-only data, so the cooked rig does not reference it.
			FCookLoadScope EditorOnlyScope(ECookLoadType::EditorOnly);
			PreviewMesh = Asset.GetPreviewMesh();
		}

		// Register the preview mesh's skeleton as UControlRig::OwnerComponent, so a construction that imports bones from the skeleton finds them.
		USkeleton* const PreviewSkeleton = PreviewMesh ? PreviewMesh->GetSkeleton() : nullptr;
		if (PreviewSkeleton)
		{
			ConstructedRig->GetDataSourceRegistry()->RegisterDataSource(UControlRig::OwnerComponent, PreviewSkeleton);
		}

		// Import the preview mesh before a rig module's construction, then put the module's sockets back under their desired
		// parents, as the asset editor does. The module's connectors then find its bones and the sockets they target.
		FDelegateHandle PreviewImportHandle;
		if (PreviewMesh && Asset.IsControlRigModule())
		{
			const TWeakObjectPtr<USkeletalMesh> WeakPreviewMesh(PreviewMesh);
			TArray<FRigSocketState> SocketStates = AssetHierarchy->GetSocketStates();
			PreviewImportHandle = ConstructedRig->OnPreConstruction_AnyThread().AddLambda(
				[WeakPreviewMesh, SocketStates = MoveTemp(SocketStates)](UControlRig* InRig, const FName& InEventName)
				{
					USkeletalMesh* const ImportedMesh = WeakPreviewMesh.Get();
					URigHierarchy* const RigHierarchy = InRig ? InRig->GetHierarchy() : nullptr;
					URigHierarchyController* const RigController = RigHierarchy ? RigHierarchy->GetController(true) : nullptr;
					if (ImportedMesh && RigController)
					{
						RigController->ImportPreviewSkeletalMesh(ImportedMesh, false, false, false, false);
						RigHierarchy->RestoreSocketsFromStates(SocketStates);
					}
				});
		}

		ConstructedRig->ExecuteConstructionEvents();

		ConstructedRig->OnPreConstruction_AnyThread().Remove(PreviewImportHandle);

		FRigPromiseDerivation PromiseDerivation(*ConstructedRig, *AssetHierarchy, PromiseStore);
		PromiseDerivation.ComputeAfterConstruction();

		// The legacy blueprint based rig type stores its hierarchy settings on the CDO.
		if (RigVMAsset->IsBlueprintAsset())
		{
			UControlRig* const DefaultRig = ConstructedRig->GetClass()->GetDefaultObject<UControlRig>();
			if (DefaultRig)
			{
				DefaultRig->HierarchySettings.PromiseStore = PromiseStore;
			}
		}
	}
}
