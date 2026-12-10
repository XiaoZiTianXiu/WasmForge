// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"

class UIKRetargeter;
class UObject;
class USkeletalMesh;
struct FAssetData;
struct FSoftObjectPath;

namespace UE::IKRigEditor::Private
{
	/**
	 * Whether a script may find or read the asset: the Content Browser shows it under the editor's folder permission list (which UEFN uses to
	 * hide folders) and the asset permission lists, as IAssetTools::IsAssetVisible decides. Everything is visible when no filtering is active.
	 * An asset in the transient package is in no folder, so it is always visible. An invalid asset data is visible (there is nothing to read).
	 */
	bool IsAssetVisible(const FAssetData& InAsset);

	/** As above, for a loaded asset; a subobject is judged by the asset that owns it. A null asset is visible. */
	bool IsAssetVisible(const UObject* InAsset);

	/**
	 * As above, for a soft reference, without loading anything: the asset data comes from the loaded object, else from the asset registry, else
	 * the package name and folder of the path are checked against the asset and folder permission lists. A path to a redirector is visible only
	 * if the asset it redirects to is visible too. A null path is visible.
	 */
	bool IsAssetVisible(const FSoftObjectPath& InAsset);

	/** The object paths of the assets, of InAssets, that are not visible (see IsAssetVisible), each once and in order. */
	TArray<FString> GetHiddenAssets(TConstArrayView<FAssetData> InAssets);

	/**
	 * The object paths of the assets a retarget with InRetargeter reads that are not visible (see IsAssetVisible): the retargeter, its IK Rigs,
	 * and the meshes, InSourceMesh and InTargetMesh or, where one is null, the preview mesh of the IK Rig on that side, which the retarget falls
	 * back to. The retargeter holds its IK Rigs by hard reference, so they are loaded with it; an IK Rig's preview mesh is a soft reference,
	 * judged without loading it, and only once the IK Rig is found visible. A hidden retargeter is reported alone, without reading its IK Rigs, and
	 * a null retargeter only has its meshes checked.
	 */
	TArray<FString> GetHiddenRetargetAssets(const UIKRetargeter* InRetargeter, const USkeletalMesh* InSourceMesh, const USkeletalMesh* InTargetMesh);

	/** The reason a script function gives for refusing to read the assets at InHiddenAssetPaths (see GetHiddenAssets). */
	FString GetHiddenAssetsReason(TConstArrayView<FString> InHiddenAssetPaths);
}
