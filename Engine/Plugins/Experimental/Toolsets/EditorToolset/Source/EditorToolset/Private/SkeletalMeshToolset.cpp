// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SkeletalMeshToolset.h"

#include "Animation/Skeleton.h"
#include "Editor.h"
#include "EditorToolsetHelpers.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "InterchangeGenericAnimationPipeline.h"
#include "InterchangeGenericAssetsPipeline.h"
#include "InterchangeGenericAssetsPipelineSharedSettings.h"
#include "InterchangeGenericMeshPipeline.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "ReferenceSkeleton.h"
#include "SkeletalMeshEditorSubsystem.h"
#include "ToolsetRegistry/AssetHelpers.h"

UAsyncImportResult* USkeletalMeshToolset::ImportFile(
	const FString& FolderPath, const FString& AssetName, const FString& SourceFile,
	USkeleton* Skeleton, bool bImportMaterials, bool bImportTextures, bool bImportAnimations,
	bool bCreatePhysicsAsset, bool bReplaceExisting, bool bSave)
{
	return UE::EditorToolset::ImportMeshFile(FolderPath, AssetName, SourceFile, bImportMaterials, bImportTextures,
		bReplaceExisting, bSave, USkeletalMesh::StaticClass(),
		[Skeleton, bImportAnimations, bCreatePhysicsAsset](UInterchangeGenericAssetsPipeline& Pipeline)
		{
			// Forces the mesh type the way UInterchangeGenericMeshPipeline does for a custom LOD
			// import, so the project's mesh-type gates cannot leave the import with no SkeletalMesh.
			if (Pipeline.CommonMeshesProperties)
			{
				Pipeline.CommonMeshesProperties->ForceAllMeshAsType = EInterchangeForceMeshType::IFMT_SkeletalMesh;
				Pipeline.CommonMeshesProperties->bConvertStaticsWithAnimatedTransformToSkeletals = false;
			}
			if (Pipeline.CommonSkeletalMeshesAndAnimationsProperties)
			{
				Pipeline.CommonSkeletalMeshesAndAnimationsProperties->bImportOnlyAnimations = false;
				Pipeline.CommonSkeletalMeshesAndAnimationsProperties->Skeleton = Skeleton;
				// Auto-select replaces Skeleton with one found in the destination folder, so it only
				// applies when the caller left the choice to the project's pipeline.
				if (Skeleton)
				{
					Pipeline.CommonSkeletalMeshesAndAnimationsProperties->bTryAutoSelectSkeleton = false;
				}
			}
			if (Pipeline.MeshPipeline)
			{
				Pipeline.MeshPipeline->bImportSkeletalMeshes = true;
				Pipeline.MeshPipeline->bImportStaticMeshes = false;
				Pipeline.MeshPipeline->bCreatePhysicsAsset = bCreatePhysicsAsset;
			}
			if (Pipeline.AnimationPipeline)
			{
				Pipeline.AnimationPipeline->bImportAnimations = bImportAnimations;
			}
		});
}

int32 USkeletalMeshToolset::GetLodCount(USkeletalMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return 0;
	}
	return USkeletalMeshEditorSubsystem::GetLODCount(Mesh);
}

int32 USkeletalMeshToolset::GetVertexCount(USkeletalMesh* Mesh, int32 LodIndex)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return 0;
	}
	if (!ValidateLodIndex(Mesh, LodIndex))
	{
		return 0;
	}
	USkeletalMeshEditorSubsystem* Smes = GetSmes();
	if (!Smes)
	{
		return 0;
	}
	return Smes->GetNumVerts(Mesh, LodIndex);
}

int32 USkeletalMeshToolset::GetSectionCount(USkeletalMesh* Mesh, int32 LodIndex)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return 0;
	}
	if (!ValidateLodIndex(Mesh, LodIndex))
	{
		return 0;
	}
	USkeletalMeshEditorSubsystem* Smes = GetSmes();
	if (!Smes)
	{
		return 0;
	}
	return Smes->GetNumSections(Mesh, LodIndex);
}

FBoxSphereBounds USkeletalMeshToolset::GetBounds(USkeletalMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return FBoxSphereBounds(ForceInit);
	}
	return Mesh->GetBounds();
}

USkeleton* USkeletalMeshToolset::GetSkeleton(USkeletalMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return nullptr;
	}
	USkeleton* Skeleton = Mesh->GetSkeleton();
	if (!Skeleton)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("%s has no skeleton assigned."), *Mesh->GetName()));
		return nullptr;
	}
	return Skeleton;
}

TOptional<TArray<FString>> USkeletalMeshToolset::TryGetBoneNames(USkeletalMesh* Mesh)
{
	USkeleton* Skeleton = GetSkeleton(Mesh);
	if (!Skeleton)
	{
		return TOptional<TArray<FString>>();
	}
	TArray<FString> Result;
	const TArray<FName> BoneNames = Skeleton->GetReferenceSkeleton().GetRawRefBoneNames();
	Result.Reserve(BoneNames.Num());
	for (const FName& BoneName : BoneNames)
	{
		Result.Add(BoneName.ToString());
	}
	return Result;
}

TArray<FString> USkeletalMeshToolset::GetBoneNames(USkeletalMesh* Mesh)
{
	return TryGetBoneNames(Mesh).Get(TArray<FString>());
}

FString USkeletalMeshToolset::GetBoneParent(USkeletalMesh* Mesh, const FString& BoneName)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return FString();
	}
	if (!ValidateBoneName(Mesh, BoneName))
	{
		return FString();
	}
	const FName Parent = USkeletalMeshEditorSubsystem::GetBoneParent(Mesh, FName(*BoneName));
	return Parent.IsNone() ? FString() : Parent.ToString();
}

TArray<FString> USkeletalMeshToolset::GetBoneChildren(USkeletalMesh* Mesh, const FString& BoneName)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return {};
	}
	if (!ValidateBoneName(Mesh, BoneName))
	{
		return {};
	}
	TArray<FString> Result;
	for (const FName& Child : USkeletalMeshEditorSubsystem::GetBoneChildren(Mesh, FName(*BoneName)))
	{
		Result.Add(Child.ToString());
	}
	return Result;
}

TArray<FString> USkeletalMeshToolset::GetMaterialSlots(USkeletalMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return {};
	}
	TArray<FString> Result;
	Result.Reserve(Mesh->GetMaterials().Num());
	for (const FSkeletalMaterial& Material : Mesh->GetMaterials())
	{
		Result.Add(Material.MaterialSlotName.ToString());
	}
	return Result;
}

UMaterialInterface* USkeletalMeshToolset::GetMaterial(USkeletalMesh* Mesh, const FString& SlotName)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return nullptr;
	}
	const int32 SlotIndex = GetMaterialSlotIndex(Mesh, SlotName);
	if (SlotIndex == INDEX_NONE)
	{
		return nullptr;
	}
	UMaterialInterface* Material = Mesh->GetMaterials()[SlotIndex].MaterialInterface;
	if (!Material)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("No material assigned to slot \"%s\" on %s."), *SlotName, *Mesh->GetName()));
		return nullptr;
	}
	return Material;
}

bool USkeletalMeshToolset::SetMaterial(USkeletalMesh* Mesh, const FString& SlotName, UMaterialInterface* Material)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return false;
	}
	const int32 SlotIndex = GetMaterialSlotIndex(Mesh, SlotName);
	if (SlotIndex == INDEX_NONE)
	{
		return false;
	}
	Mesh->Modify();
	Mesh->GetMaterials()[SlotIndex].MaterialInterface = Material;
	return Mesh->GetMaterials()[SlotIndex].MaterialInterface == Material;
}

UPhysicsAsset* USkeletalMeshToolset::GetPhysicsAsset(USkeletalMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return nullptr;
	}
	UPhysicsAsset* PhysicsAsset = Mesh->GetPhysicsAsset();
	if (!PhysicsAsset)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("%s has no physics asset assigned."), *Mesh->GetName()));
		return nullptr;
	}
	return PhysicsAsset;
}

bool USkeletalMeshToolset::AssignPhysicsAsset(USkeletalMesh* Mesh, UPhysicsAsset* PhysicsAsset)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return false;
	}
	return USkeletalMeshEditorSubsystem::AssignPhysicsAsset(Mesh, PhysicsAsset);
}

TArray<FString> USkeletalMeshToolset::GetMorphTargetNames(USkeletalMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return {};
	}
	return Mesh->K2_GetAllMorphTargetNames();
}

USkeletalMeshSocket* USkeletalMeshToolset::AddSocket(
	USkeletalMesh* Mesh, const FString& SocketName, const FString& BoneName)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return nullptr;
	}
	if (!ValidateBoneName(Mesh, BoneName))
	{
		return nullptr;
	}
	USkeletalMeshSocket* NewSocket = NewObject<USkeletalMeshSocket>(Mesh);
	NewSocket->SocketName = FName(*SocketName);
	NewSocket->BoneName = FName(*BoneName);
	Mesh->Modify();
	Mesh->AddSocket(NewSocket, false);
	return NewSocket;
}

TArray<FString> USkeletalMeshToolset::GetSocketNames(USkeletalMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return {};
	}
	TArray<FString> Result;
	const int32 SocketCount = Mesh->NumSockets();
	Result.Reserve(SocketCount);
	for (int32 Index = 0; Index < SocketCount; ++Index)
	{
		if (USkeletalMeshSocket* Socket = Mesh->GetSocketByIndex(Index))
		{
			Result.Add(Socket->SocketName.ToString());
		}
	}
	return Result;
}

FString USkeletalMeshToolset::GetSocketBone(USkeletalMesh* Mesh, const FString& SocketName)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return FString();
	}
	USkeletalMeshSocket* Socket = FindSocket(Mesh, SocketName);
	return Socket ? Socket->BoneName.ToString() : FString();
}

FTransform USkeletalMeshToolset::GetSocketTransform(USkeletalMesh* Mesh, const FString& SocketName)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return FTransform::Identity;
	}
	USkeletalMeshSocket* Socket = FindSocket(Mesh, SocketName);
	if (!Socket)
	{
		return FTransform::Identity;
	}
	return FTransform(Socket->RelativeRotation.Quaternion(), Socket->RelativeLocation, Socket->RelativeScale);
}

void USkeletalMeshToolset::SetSocketTransform(
	USkeletalMesh* Mesh, const FString& SocketName, TOptional<FVector> Translation, TOptional<FRotator> Rotation,
	TOptional<FVector> Scale)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return;
	}
	USkeletalMeshSocket* Socket = FindSocket(Mesh, SocketName);
	if (!Socket)
	{
		return;
	}
	FTransform Transform(Socket->RelativeRotation.Quaternion(), Socket->RelativeLocation, Socket->RelativeScale);
	if (Translation.IsSet())
	{
		Transform.SetTranslation(Translation.GetValue());
	}
	if (Rotation.IsSet())
	{
		Transform.SetRotation(Rotation.GetValue().Quaternion());
	}
	if (Scale.IsSet())
	{
		Transform.SetScale3D(Scale.GetValue());
	}
	Socket->SetSocketLocalTransform(Transform);
}

bool USkeletalMeshToolset::RemoveSocket(USkeletalMesh* Mesh, const FString& SocketName)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return false;
	}
	if (!FindSocket(Mesh, SocketName))
	{
		return false;
	}
	return USkeletalMeshEditorSubsystem::RemoveSocket(Mesh, FName(*SocketName));
}

bool USkeletalMeshToolset::RenameSocket(USkeletalMesh* Mesh, const FString& OldName, const FString& NewName)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return false;
	}
	if (!FindSocket(Mesh, OldName))
	{
		return false;
	}
	return USkeletalMeshEditorSubsystem::RenameSocket(Mesh, FName(*OldName), FName(*NewName));
}

bool USkeletalMeshToolset::ValidateLodIndex(USkeletalMesh* Mesh, int32 LodIndex)
{
	const int32 LodCount = USkeletalMeshEditorSubsystem::GetLODCount(Mesh);
	if (LodIndex < 0 || LodIndex >= LodCount)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("LOD index %d is out of range. Mesh has %d LODs."), LodIndex, LodCount));
		return false;
	}
	return true;
}

int32 USkeletalMeshToolset::GetMaterialSlotIndex(const USkeletalMesh* Mesh, const FString& SlotName)
{
	const TArray<FSkeletalMaterial>& Materials = Mesh->GetMaterials();
	for (int32 Index = 0; Index < Materials.Num(); ++Index)
	{
		if (Materials[Index].MaterialSlotName.ToString() == SlotName)
		{
			return Index;
		}
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("Material slot \"%s\" not found on %s."), *SlotName, *Mesh->GetName()));
	return INDEX_NONE;
}

bool USkeletalMeshToolset::ValidateBoneName(USkeletalMesh* Mesh, const FString& BoneName)
{
	TOptional<TArray<FString>> BoneNames = TryGetBoneNames(Mesh);
	if (!BoneNames.IsSet())
	{
		// GetSkeleton (via TryGetBoneNames) already raised the real error (e.g. Mesh has no
		// skeleton assigned) -- don't raise a second, misleading "bone not found" on top of it.
		return false;
	}
	if (!BoneNames->Contains(BoneName))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Bone \"%s\" not found on %s."), *BoneName, *Mesh->GetName()));
		return false;
	}
	return true;
}

USkeletalMeshSocket* USkeletalMeshToolset::FindSocket(USkeletalMesh* Mesh, const FString& SocketName)
{
	USkeletalMeshSocket* Socket = Mesh->FindSocket(FName(*SocketName));
	if (!Socket)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Socket \"%s\" not found on %s."), *SocketName, *Mesh->GetName()));
		return nullptr;
	}
	return Socket;
}

USkeletalMeshEditorSubsystem* USkeletalMeshToolset::GetSmes()
{
	USkeletalMeshEditorSubsystem* Smes =
		GEditor ? GEditor->GetEditorSubsystem<USkeletalMeshEditorSubsystem>() : nullptr;
	if (!Smes)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("The skeletal mesh editor subsystem is unavailable."));
	}
	return Smes;
}
