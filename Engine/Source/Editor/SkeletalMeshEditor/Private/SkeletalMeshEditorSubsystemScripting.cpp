// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SkeletalMeshEditorSubsystem.h"

#include "AnimPreviewInstance.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "Animation/MorphTarget.h"
#include "Animation/Skeleton.h"
#include "AnimationRuntime.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetScriptingUtils.h"
#include "BoneProxy.h"
#include "ClothingAssetBase.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshLODSettings.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/SkinnedAssetCommon.h"
#include "HAL/PlatformTime.h"
#include "IEditableSkeleton.h"
#include "IMeshReductionManagerModule.h"
#include "IPersonaPreviewScene.h"
#include "IPersonaToolkit.h"
#include "ISkeletalMeshEditor.h"
#include "ISkeletonEditorModule.h"
#include "InterchangeManager.h"
#include "InterchangeMeshUtilities.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "Kismet/KismetSystemLibrary.h"
#include "LODUtilities.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ObjectTools.h"
#include "PersonaUtils.h"
#include "PhysicsAssetUtils.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "ScopedTransaction.h"
#include "SkeletalMeshNotifier.h"
#include "SkeletalMeshTypes.h"
#include "SkinWeightProfileHelpers.h"
#include "SkinWeightsUtilities.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Package.h"
#include "UObject/PropertyAccessUtil.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "SkeletalMeshEditorSubsystemScripting"

namespace UE::SkeletalMeshEditorScripting::Private
{
	namespace ErrorCode
	{
		static const TCHAR* InvalidArgument = TEXT("InvalidArgument");
		static const TCHAR* NotFound = TEXT("NotFound");
		static const TCHAR* ReadOnly = TEXT("ReadOnly");
		static const TCHAR* OperationFailed = TEXT("OperationFailed");
	}

	constexpr int32 MaxNamesInErrorMessage = 40;

	/** How long an asynchronous call waits for its work and the build of the mesh. */
	constexpr double AsyncTimeoutSeconds = 600.0;

	/** Raises a script error prefixed with "[Code:Argument]", which Python gets as an exception. */
	void RaiseError(const TCHAR* Code, const TCHAR* Argument, const FString& Message)
	{
		const FString FullMessage = FString::Printf(TEXT("[%s:%s] %s"), Code, Argument, *Message);
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(FullMessage);
		}
		else
		{
			// RaiseScriptError is silent without a script frame, which is the case when called from C++.
			UE_LOGF(LogSkeletalMeshEditorSubsystem, Error, "%ls", *FullMessage);
		}
	}

	FString JoinNames(const TArray<FString>& Names)
	{
		if (Names.IsEmpty())
		{
			return TEXT("(none)");
		}
		if (Names.Num() > MaxNamesInErrorMessage)
		{
			TArray<FString> Truncated(Names.GetData(), MaxNamesInErrorMessage);
			return FString::Join(Truncated, TEXT(", ")) + FString::Printf(TEXT(", ... (%d more)"), Names.Num() - MaxNamesInErrorMessage);
		}
		return FString::Join(Names, TEXT(", "));
	}

	/** Checks that the user could see, and edit if bForWrite, the asset the object is or belongs to in the content browser. */
	bool ValidateAsset(const UObject* Object, const TCHAR* ArgumentName, bool bForWrite)
	{
		// Transient objects (e.g. in tests) have no folder, so the permission lists do not apply to them.
		const UObject* Asset = AssetScriptingUtils::GetOwningAsset(Object);
		if (!Asset)
		{
			return true;
		}
		switch (AssetScriptingUtils::GetAssetAccess(*Asset, bForWrite))
		{
		case AssetScriptingUtils::EAssetAccess::PathNotAllowed:
		case AssetScriptingUtils::EAssetAccess::NotVisible:
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("Asset '%s' is not accessible."), *AssetScriptingUtils::ConvertToVirtualPath(*Asset)));
			return false;
		case AssetScriptingUtils::EAssetAccess::ReadOnly:
			RaiseError(ErrorCode::ReadOnly, ArgumentName, FString::Printf(TEXT("Asset '%s' is read-only."), *AssetScriptingUtils::ConvertToVirtualPath(*Asset)));
			return false;
		default:
			return true;
		}
	}

	bool ValidateMesh(const USkeletalMesh* SkeletalMesh, bool bForWrite, const TSet<TObjectKey<USkeletalMesh>>& BusyMeshes)
	{
		if (!SkeletalMesh)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("SkeletalMesh"), TEXT("SkeletalMesh is null."));
			return false;
		}
		if (bForWrite && BusyMeshes.Contains(SkeletalMesh))
		{
			RaiseError(ErrorCode::OperationFailed, TEXT("SkeletalMesh"), TEXT("An asynchronous edit of the mesh has not completed yet. Await its result first."));
			return false;
		}
		return ValidateAsset(SkeletalMesh, TEXT("SkeletalMesh"), bForWrite);
	}

	/** The path of an object as the user sees it: virtual for an asset, empty for none. */
	FString GetObjectPath(const UObject* Object)
	{
		if (!Object)
		{
			return FString();
		}
		return AssetScriptingUtils::GetOwningAsset(Object) ? AssetScriptingUtils::ConvertToVirtualPath(Object->GetPathName()) : Object->GetPathName();
	}

	/** Checks that an asset may reference another, as the editor's asset pickers do. */
	bool ValidateReference(const UObject* ReferencingAsset, const FAssetData& Referenced, const TCHAR* ArgumentName)
	{
		FText FailureReason;
		if (!AssetScriptingUtils::PassesAssetReferenceFilter(ReferencingAsset, Referenced, &FailureReason))
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName, FString::Printf(TEXT("Cannot reference '%s': %s"),
				*AssetScriptingUtils::ConvertToVirtualPath(Referenced.GetObjectPathString()), *FailureReason.ToString()));
			return false;
		}
		return true;
	}

	/** ValidateReference for an object. Transient objects pass. */
	bool ValidateReference(const UObject* ReferencingAsset, const UObject* Referenced, const TCHAR* ArgumentName)
	{
		return !Referenced || !AssetScriptingUtils::GetOwningAsset(Referenced) || ValidateReference(ReferencingAsset, FAssetData(Referenced), ArgumentName);
	}

	/** Loads an asset a user gave the path of, if the user can see it. Raises and returns null otherwise. */
	template<typename ObjectType>
	ObjectType* LoadAsset(const FString& Path, const TCHAR* ArgumentName)
	{
		AssetScriptingUtils::EAssetAccess Access;
		ObjectType* Object = AssetScriptingUtils::LoadAccessibleObject<ObjectType>(Path, &Access);
		if (!Object)
		{
			RaiseError(ErrorCode::NotFound, ArgumentName, Access == AssetScriptingUtils::EAssetAccess::Allowed
				? FString::Printf(TEXT("No %s at '%s'."), *ObjectType::StaticClass()->GetName(), *Path)
				: FString::Printf(TEXT("Asset '%s' is not accessible."), *Path));
		}
		return Object;
	}

	/** Checks a path for a new asset: valid, free, and in a folder the user can write to. Returns the internal package name. */
	bool ValidateNewAssetPath(const FString& AssetPath, FString& OutPackageName)
	{
		FText Reason;
		switch (AssetScriptingUtils::ResolveNewAssetPath(AssetPath, OutPackageName, &Reason))
		{
		case AssetScriptingUtils::ENewAssetPath::Invalid:
			RaiseError(ErrorCode::InvalidArgument, TEXT("AssetPath"), FString::Printf(TEXT("Invalid asset path '%s': %s"), *AssetPath, *Reason.ToString()));
			return false;
		case AssetScriptingUtils::ENewAssetPath::AlreadyExists:
			RaiseError(ErrorCode::InvalidArgument, TEXT("AssetPath"), FString::Printf(TEXT("An asset already exists at '%s'."), *AssetPath));
			return false;
		case AssetScriptingUtils::ENewAssetPath::ReadOnly:
			RaiseError(ErrorCode::ReadOnly, TEXT("AssetPath"), FString::Printf(TEXT("Folder '%s' is read-only."), *FPackageName::GetLongPackagePath(OutPackageName)));
			return false;
		case AssetScriptingUtils::ENewAssetPath::NotVisible:
			RaiseError(ErrorCode::NotFound, TEXT("AssetPath"), FString::Printf(TEXT("Folder '%s' is not accessible."), *FPackageName::GetLongPackagePath(OutPackageName)));
			return false;
		case AssetScriptingUtils::ENewAssetPath::PathNotAllowed:
			RaiseError(ErrorCode::InvalidArgument, TEXT("AssetPath"), FString::Printf(TEXT("Asset path '%s' is not allowed in this editor."), *AssetPath));
			return false;
		default:
			return true;
		}
	}

	/** Checks a name a user gave for something to create or rename, e.g. a socket. */
	bool ValidateNewName(const FString& Name, const TCHAR* ArgumentName)
	{
		FText Reason;
		if (Name.TrimStartAndEnd() != Name || !FName::IsValidXName(Name, INVALID_OBJECTNAME_CHARACTERS, &Reason) || FName(*Name).IsNone())
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName, FString::Printf(TEXT("'%s' is not a valid name. %s"), *Name, *Reason.ToString()));
			return false;
		}
		return true;
	}

	bool ValidateFilePath(const FString& FilePath)
	{
		if (!FPaths::FileExists(FilePath))
		{
			RaiseError(ErrorCode::NotFound, TEXT("FilePath"), FString::Printf(TEXT("No file at '%s'."), *FilePath));
			return false;
		}
		return true;
	}

	bool ValidateLOD(const USkeletalMesh* SkeletalMesh, int32 LODIndex, const TCHAR* ArgumentName = TEXT("LODIndex"))
	{
		if (!SkeletalMesh->IsValidLODIndex(LODIndex))
		{
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("No LOD %d. The mesh has %d LODs."), LODIndex, SkeletalMesh->GetLODNum()));
			return false;
		}
		return true;
	}

	FSkeletalMeshLODModel* GetLODModel(USkeletalMesh* SkeletalMesh, int32 LODIndex)
	{
		FSkeletalMeshModel* Model = SkeletalMesh->GetImportedModel();
		return Model && Model->LODModels.IsValidIndex(LODIndex) ? &Model->LODModels[LODIndex] : nullptr;
	}

	TArray<FString> GetBoneNames(const FReferenceSkeleton& RefSkeleton)
	{
		TArray<FString> Names;
		for (const FMeshBoneInfo& BoneInfo : RefSkeleton.GetRawRefBoneInfo())
		{
			Names.Add(BoneInfo.Name.ToString());
		}
		return Names;
	}

	bool ValidateBone(const FReferenceSkeleton& RefSkeleton, const FString& BoneName, const TCHAR* ArgumentName)
	{
		if (RefSkeleton.FindRawBoneIndex(FName(*BoneName)) == INDEX_NONE)
		{
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("No bone '%s'. Bones: %s."), *BoneName, *JoinNames(GetBoneNames(RefSkeleton))));
			return false;
		}
		return true;
	}

	/** The sockets of the mesh, then those of its skeleton that the mesh does not override, as USkeletalMesh::FindSocket looks for them. */
	TArray<USkeletalMeshSocket*> GetSockets(USkeletalMesh* SkeletalMesh)
	{
		TArray<USkeletalMeshSocket*> Sockets;
		for (USkeletalMeshSocket* Socket : SkeletalMesh->GetMeshOnlySocketList())
		{
			if (Socket)
			{
				Sockets.Add(Socket);
			}
		}
		if (const USkeleton* Skeleton = SkeletalMesh->GetSkeleton())
		{
			const int32 NumMeshSockets = Sockets.Num();
			for (USkeletalMeshSocket* Socket : Skeleton->Sockets)
			{
				const bool bIsOverridden = Socket && MakeArrayView(Sockets.GetData(), NumMeshSockets).ContainsByPredicate(
					[Socket](const USkeletalMeshSocket* MeshSocket) { return MeshSocket->SocketName == Socket->SocketName; });
				if (Socket && !bIsOverridden)
				{
					Sockets.Add(Socket);
				}
			}
		}
		return Sockets;
	}

	TArray<FString> GetSocketNames(USkeletalMesh* SkeletalMesh)
	{
		TArray<FString> Names;
		for (const USkeletalMeshSocket* Socket : GetSockets(SkeletalMesh))
		{
			Names.Add(Socket->SocketName.ToString());
		}
		return Names;
	}

	USkeletalMeshSocket* ResolveSocket(USkeletalMesh* SkeletalMesh, const FString& SocketName, const TCHAR* ArgumentName = TEXT("SocketName"))
	{
		USkeletalMeshSocket* Socket = SkeletalMesh->FindSocket(FName(*SocketName));
		if (!Socket)
		{
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("No socket '%s'. Sockets: %s."), *SocketName, *JoinNames(GetSocketNames(SkeletalMesh))));
		}
		return Socket;
	}

	bool IsOnSkeleton(const USkeletalMesh* SkeletalMesh, const USkeletalMeshSocket* Socket)
	{
		return SkeletalMesh->GetSkeleton() && Socket->GetOuter() == SkeletalMesh->GetSkeleton();
	}

	/** Raises if the socket is on the skeleton and the user cannot edit the skeleton. */
	bool ValidateSocketForWrite(const USkeletalMesh* SkeletalMesh, const USkeletalMeshSocket* Socket)
	{
		return !IsOnSkeleton(SkeletalMesh, Socket) || ValidateAsset(SkeletalMesh->GetSkeleton(), TEXT("SocketName"), true);
	}

	TArray<FString> GetMaterialSlotNames(const USkeletalMesh* SkeletalMesh)
	{
		TArray<FString> Names;
		for (const FSkeletalMaterial& Material : SkeletalMesh->GetMaterials())
		{
			Names.Add(Material.MaterialSlotName.ToString());
		}
		return Names;
	}

	int32 ResolveMaterialSlot(const USkeletalMesh* SkeletalMesh, const FString& SlotName, const TCHAR* ArgumentName = TEXT("SlotName"))
	{
		const FName Name(*SlotName);
		const int32 Index = SkeletalMesh->GetMaterials().IndexOfByPredicate([Name](const FSkeletalMaterial& Material) { return Material.MaterialSlotName == Name; });
		if (Index == INDEX_NONE)
		{
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("No material slot '%s'. Material slots: %s."), *SlotName, *JoinNames(GetMaterialSlotNames(SkeletalMesh))));
		}
		return Index;
	}

	/** Checks that no other material slot has the name, as the slots are found by name. */
	bool ValidateNewMaterialSlotName(const USkeletalMesh* SkeletalMesh, FName Name, int32 SlotIndex, const TCHAR* ArgumentName)
	{
		if (!ValidateNewName(Name.ToString(), ArgumentName))
		{
			return false;
		}
		const TArray<FSkeletalMaterial>& Materials = SkeletalMesh->GetMaterials();
		for (int32 Index = 0; Index < Materials.Num(); ++Index)
		{
			if (Index != SlotIndex && Materials[Index].MaterialSlotName == Name)
			{
				RaiseError(ErrorCode::InvalidArgument, ArgumentName, FString::Printf(TEXT("A material slot named '%s' already exists."), *Name.ToString()));
				return false;
			}
		}
		return true;
	}

	TArray<FString> GetMorphTargetNames(const USkeletalMesh* SkeletalMesh)
	{
		TArray<FString> Names;
		for (const UMorphTarget* MorphTarget : SkeletalMesh->GetMorphTargets())
		{
			if (MorphTarget)
			{
				Names.Add(MorphTarget->GetName());
			}
		}
		return Names;
	}

	bool ValidateMorphTarget(const USkeletalMesh* SkeletalMesh, const FString& MorphTargetName, const TCHAR* ArgumentName)
	{
		if (!SkeletalMesh->FindMorphTarget(FName(*MorphTargetName)))
		{
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("No morph target '%s'. Morph targets: %s."), *MorphTargetName, *JoinNames(GetMorphTargetNames(SkeletalMesh))));
			return false;
		}
		return true;
	}

	TArray<FString> GetSkinWeightProfileNames(const USkeletalMesh* SkeletalMesh)
	{
		TArray<FString> Names;
		for (const FSkinWeightProfileInfo& Profile : SkeletalMesh->GetSkinWeightProfiles())
		{
			Names.Add(Profile.Name.ToString());
		}
		return Names;
	}

	/** The sections of a LOD as the editor shows them: a section the build split into chunks is its first chunk. */
	TArray<int32> GetSectionIndices(const FSkeletalMeshLODModel& LODModel)
	{
		TArray<int32> Indices;
		for (int32 SectionIndex = 0; SectionIndex < LODModel.Sections.Num(); ++SectionIndex)
		{
			if (LODModel.Sections[SectionIndex].ChunkedParentSectionIndex == INDEX_NONE)
			{
				Indices.Add(SectionIndex);
			}
		}
		return Indices;
	}

	/** The section and the chunks the build split it into, which follow it. */
	TArray<int32> GetSectionChunks(const FSkeletalMeshLODModel& LODModel, int32 SectionIndex)
	{
		TArray<int32> Chunks = { SectionIndex };
		for (int32 ChunkIndex = SectionIndex + 1; ChunkIndex < LODModel.Sections.Num() && LODModel.Sections[ChunkIndex].ChunkedParentSectionIndex == SectionIndex; ++ChunkIndex)
		{
			Chunks.Add(ChunkIndex);
		}
		return Chunks;
	}

	FSkeletalMeshLODModel* ResolveSection(USkeletalMesh* SkeletalMesh, int32 LODIndex, int32 SectionIndex)
	{
		if (!ValidateLOD(SkeletalMesh, LODIndex))
		{
			return nullptr;
		}
		FSkeletalMeshLODModel* LODModel = GetLODModel(SkeletalMesh, LODIndex);
		if (!LODModel || !GetSectionIndices(*LODModel).Contains(SectionIndex))
		{
			TArray<FString> Indices;
			if (LODModel)
			{
				for (int32 Index : GetSectionIndices(*LODModel))
				{
					Indices.Add(FString::FromInt(Index));
				}
			}
			RaiseError(ErrorCode::NotFound, TEXT("SectionIndex"), FString::Printf(TEXT("No section %d in LOD %d. Sections: %s."), SectionIndex, LODIndex, *JoinNames(Indices)));
			return nullptr;
		}
		return LODModel;
	}

	/** The material slot a section uses, after the override of its LOD. */
	int32 GetSectionMaterialIndex(const USkeletalMesh* SkeletalMesh, int32 LODIndex, const FSkelMeshSection& Section, int32 SectionIndex)
	{
		const FSkeletalMeshLODInfo* LODInfo = SkeletalMesh->GetLODInfo(LODIndex);
		if (LODInfo && LODInfo->LODMaterialMap.IsValidIndex(SectionIndex) && LODInfo->LODMaterialMap[SectionIndex] != INDEX_NONE)
		{
			return LODInfo->LODMaterialMap[SectionIndex];
		}
		return Section.MaterialIndex;
	}

	FString ChannelToString(ESkinVertexColorChannel Channel)
	{
		switch (Channel)
		{
		case ESkinVertexColorChannel::Red:
			return TEXT("Red");
		case ESkinVertexColorChannel::Green:
			return TEXT("Green");
		case ESkinVertexColorChannel::Blue:
			return TEXT("Blue");
		default:
			return TEXT("None");
		}
	}

	bool ChannelFromString(const FString& Name, ESkinVertexColorChannel& OutChannel)
	{
		for (ESkinVertexColorChannel Channel : { ESkinVertexColorChannel::Red, ESkinVertexColorChannel::Green, ESkinVertexColorChannel::Blue, ESkinVertexColorChannel::None })
		{
			if (Name.Equals(ChannelToString(Channel), ESearchCase::IgnoreCase))
			{
				OutChannel = Channel;
				return true;
			}
		}
		RaiseError(ErrorCode::InvalidArgument, TEXT("Settings"), FString::Printf(TEXT("'%s' is not a vertex color channel. Channels: Red, Green, Blue, None."), *Name));
		return false;
	}

	FSkeletalMeshEditorMeshInfo MakeMeshInfo(USkeletalMesh* SkeletalMesh)
	{
		FSkeletalMeshEditorMeshInfo Info;
		if (!SkeletalMesh)
		{
			return Info;
		}
		Info.Skeleton = GetObjectPath(SkeletalMesh->GetSkeleton());
		Info.PhysicsAsset = GetObjectPath(SkeletalMesh->GetPhysicsAsset());
		Info.ShadowPhysicsAsset = GetObjectPath(SkeletalMesh->GetShadowPhysicsAsset());
		Info.NumBones = SkeletalMesh->GetRefSkeleton().GetRawBoneNum();
		Info.NumLODs = SkeletalMesh->GetLODNum();
		Info.MaterialSlotNames = GetMaterialSlotNames(SkeletalMesh);
		Info.SocketNames = GetSocketNames(SkeletalMesh);
		Info.MorphTargetNames = GetMorphTargetNames(SkeletalMesh);
		Info.SkinWeightProfileNames = GetSkinWeightProfileNames(SkeletalMesh);
		return Info;
	}

	FSkeletalMeshEditorSocketInfo MakeSocketInfo(const USkeletalMesh* SkeletalMesh, const USkeletalMeshSocket& Socket)
	{
		FSkeletalMeshEditorSocketInfo Info;
		Info.Name = Socket.SocketName.ToString();
		Info.BoneName = Socket.BoneName.ToString();
		Info.RelativeLocation = Socket.RelativeLocation;
		Info.RelativeRotation = Socket.RelativeRotation;
		Info.RelativeScale = Socket.RelativeScale;
		Info.bForceAlwaysAnimated = Socket.bForceAlwaysAnimated;
		Info.bIsOnSkeleton = IsOnSkeleton(SkeletalMesh, &Socket);
		return Info;
	}

	FSkeletalMeshEditorLODInfo MakeLODInfo(USkeletalMesh* SkeletalMesh, int32 LODIndex)
	{
		FSkeletalMeshEditorLODInfo Info;
		Info.Index = LODIndex;
		if (const FSkeletalMeshLODInfo* LODInfo = SkeletalMesh->GetLODInfo(LODIndex))
		{
			Info.ScreenSize = LODInfo->ScreenSize.Default;
			Info.bIsGenerated = LODInfo->bHasBeenSimplified;
			Info.SourceFile = LODInfo->SourceImportFilename;
		}
		if (const FSkeletalMeshLODModel* LODModel = GetLODModel(SkeletalMesh, LODIndex))
		{
			Info.NumSections = GetSectionIndices(*LODModel).Num();
			Info.NumVertices = LODModel->NumVertices;
			for (const FSkelMeshSection& Section : LODModel->Sections)
			{
				Info.NumTriangles += Section.NumTriangles;
			}
		}
		return Info;
	}

	FSkeletalMeshEditorSectionInfo MakeSectionInfo(USkeletalMesh* SkeletalMesh, int32 LODIndex, const FSkeletalMeshLODModel& LODModel, int32 SectionIndex)
	{
		const FSkelMeshSection& Section = LODModel.Sections[SectionIndex];
		FSkeletalMeshEditorSectionInfo Info;
		Info.Index = SectionIndex;
		const int32 MaterialIndex = GetSectionMaterialIndex(SkeletalMesh, LODIndex, Section, SectionIndex);
		if (SkeletalMesh->GetMaterials().IsValidIndex(MaterialIndex))
		{
			Info.MaterialSlotName = SkeletalMesh->GetMaterials()[MaterialIndex].MaterialSlotName.ToString();
		}
		for (int32 ChunkIndex : GetSectionChunks(LODModel, SectionIndex))
		{
			Info.NumVertices += LODModel.Sections[ChunkIndex].NumVertices;
			Info.NumTriangles += LODModel.Sections[ChunkIndex].NumTriangles;
		}
		if (Section.ClothingData.AssetGuid.IsValid())
		{
			for (const UClothingAssetBase* ClothingAsset : SkeletalMesh->GetMeshClothingAssets())
			{
				if (ClothingAsset && ClothingAsset->GetAssetGuid() == Section.ClothingData.AssetGuid)
				{
					Info.ClothingAssetName = ClothingAsset->GetName();
				}
			}
		}
		Info.Settings.bDisabled = Section.bDisabled;
		Info.Settings.bCastShadow = Section.bCastShadow;
		Info.Settings.bVisibleInRayTracing = Section.bVisibleInRayTracing;
		Info.Settings.bRecomputeTangent = Section.bRecomputeTangent;
		Info.Settings.RecomputeTangentsVertexMaskChannel = ChannelToString(Section.RecomputeTangentsVertexMaskChannel);
		Info.Settings.GenerateUpToLODIndex = Section.GenerateUpToLodIndex;
		return Info;
	}

	FSkeletalMeshEditorMaterialSlotInfo MakeMaterialSlotInfo(const FSkeletalMaterial& Material)
	{
		FSkeletalMeshEditorMaterialSlotInfo Info;
		Info.Name = Material.MaterialSlotName.ToString();
		Info.ImportedName = Material.ImportedMaterialSlotName.ToString();
		Info.Material = GetObjectPath(Material.MaterialInterface);
		Info.OverlayMaterial = GetObjectPath(Material.OverlayMaterialInterface);
		return Info;
	}

	/** Sends the change notifications of the details panel around the edit of a property, possibly in a struct of an array. */
	class FScopedPropertyEdit
	{
	public:
		FScopedPropertyEdit(UObject* Object, TConstArrayView<FProperty*> PropertyChain, const TMap<FString, int32>& ElementIndices)
		{
			check(Object && !PropertyChain.IsEmpty());
			ChangeNotify.ChangeType = EPropertyChangeType::ValueSet;
			ChangeNotify.ChangedObject = Object;
			ChangeNotify.NotifyMode = EPropertyAccessChangeNotifyMode::Always;
			ChangeNotify.ElementIndicesMap = ElementIndices;
			for (FProperty* Property : PropertyChain)
			{
				ChangeNotify.ChangedPropertyChain.AddTail(Property);
			}
			ChangeNotify.ChangedPropertyChain.SetActiveMemberPropertyNode(PropertyChain[0]);
			ChangeNotify.ChangedPropertyChain.SetActivePropertyNode(PropertyChain.Last());
			constexpr bool bIdenticalValue = false;
			PropertyAccessUtil::EmitPreChangeNotify(&ChangeNotify, bIdenticalValue);
		}

		~FScopedPropertyEdit()
		{
			constexpr bool bIdenticalValue = false;
			PropertyAccessUtil::EmitPostChangeNotify(&ChangeNotify, bIdenticalValue);
		}

	private:
		FPropertyAccessChangeNotify ChangeNotify;
	};

	/** Properties a script edits as text: those of an object, or of a struct in an array property of an object. */
	struct FPropertyTarget
	{
		/** Modified and notified of the changes. */
		UObject* Object = nullptr;
		void* Container = nullptr;
		const UStruct* Struct = nullptr;
		/** The array property of Object holding Container, null when Container is Object. */
		FArrayProperty* ArrayProperty = nullptr;
		int32 ArrayIndex = INDEX_NONE;
		/** Properties edited with other functions. */
		TArray<FName> ExcludedProperties;
		/** For messages, e.g. "LOD 1". */
		FString Description;
	};

	FPropertyTarget MakeMeshTarget(USkeletalMesh* SkeletalMesh)
	{
		FPropertyTarget Target;
		Target.Object = SkeletalMesh;
		Target.Container = SkeletalMesh;
		Target.Struct = USkeletalMesh::StaticClass();
		Target.ExcludedProperties = { TEXT("Materials"), TEXT("SourceModels"), TEXT("MorphTargets"), TEXT("MeshClothingAssets"), TEXT("SkinWeightProfiles") };
		Target.Description = TEXT("the mesh");
		return Target;
	}

	FPropertyTarget MakeLODTarget(USkeletalMesh* SkeletalMesh, int32 LODIndex)
	{
		FPropertyTarget Target;
		Target.Object = SkeletalMesh;
		Target.Container = &SkeletalMesh->GetSourceModel(LODIndex);
		Target.Struct = FSkeletalMeshSourceModel::StaticStruct();
		Target.ArrayProperty = FindFProperty<FArrayProperty>(USkeletalMesh::StaticClass(), TEXT("SourceModels"));
		Target.ArrayIndex = LODIndex;
		Target.Description = FString::Printf(TEXT("LOD %d"), LODIndex);
		return Target;
	}

	FPropertyTarget MakeMaterialSlotTarget(USkeletalMesh* SkeletalMesh, int32 SlotIndex)
	{
		FPropertyTarget Target;
		Target.Object = SkeletalMesh;
		Target.Container = &SkeletalMesh->GetMaterials()[SlotIndex];
		Target.Struct = FSkeletalMaterial::StaticStruct();
		Target.ArrayProperty = FindFProperty<FArrayProperty>(USkeletalMesh::StaticClass(), TEXT("Materials"));
		Target.ArrayIndex = SlotIndex;
		Target.Description = FString::Printf(TEXT("material slot '%s'"), *SkeletalMesh->GetMaterials()[SlotIndex].MaterialSlotName.ToString());
		return Target;
	}

	FPropertyTarget MakeSocketTarget(USkeletalMeshSocket* Socket)
	{
		FPropertyTarget Target;
		Target.Object = Socket;
		Target.Container = Socket;
		Target.Struct = USkeletalMeshSocket::StaticClass();
		Target.Description = FString::Printf(TEXT("socket '%s'"), *Socket->SocketName.ToString());
		return Target;
	}

	/**
	 * The properties the details panel lets a user edit. Instanced objects are left out, as a value in text would not
	 * create them as the editor does.
	 */
	TArray<FProperty*> GetEditableProperties(const FPropertyTarget& Target)
	{
		TArray<FProperty*> Properties;
		for (TFieldIterator<FProperty> It(Target.Struct, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			FProperty* Property = *It;
			if (Property->HasAnyPropertyFlags(CPF_Edit)
				&& !Property->HasAnyPropertyFlags(CPF_EditConst | CPF_Transient | CPF_Deprecated | CPF_ContainsInstancedReference | CPF_InstancedReference | CPF_PersistentInstance)
				&& !Target.ExcludedProperties.Contains(Property->GetFName()))
			{
				Properties.Add(Property);
			}
		}
		return Properties;
	}

	/**
	 * Exports against a fresh value, the one an import starts from: without it, a struct's fields are compared with
	 * zero, so that e.g. an empty string field whose struct default is not empty would be left out and lost on import.
	 */
	FString ExportPropertyValue(const FProperty* Property, const void* Container)
	{
		const FDefaultConstructedPropertyElement Defaults(Property);
		FString Value;
		Property->ExportTextItem_Direct(Value, Property->ContainerPtrToValuePtr<void>(Container), Defaults.GetObjAddress(), nullptr, PPF_None);
		return AssetScriptingUtils::ConvertToVirtualPathsInText(Value);
	}

	TMap<FString, FString> GetPropertyValues(const FPropertyTarget& Target)
	{
		TMap<FString, FString> Values;
		for (const FProperty* Property : GetEditableProperties(Target))
		{
			Values.Add(Property->GetName(), ExportPropertyValue(Property, Target.Container));
		}
		return Values;
	}

	/** Checks a value imported for a property before it is set; raises and returns false to refuse it. */
	using FValidateValue = TFunctionRef<bool(const FProperty& Property, const void* Value, const FString& PropertyName)>;

	/**
	 * Sets properties from text, all or none: every value is imported into a copy and checked first, as a failed import
	 * can write part of a value and skips the reference checks. Then one undo step sets them, with the notifications of
	 * the details panel.
	 */
	bool SetPropertyValues(const FPropertyTarget& Target, const TMap<FString, FString>& Properties, const UObject* ReferencingAsset, const FText& TransactionName, FValidateValue ValidateValue)
	{
		const TArray<FProperty*> EditableProperties = GetEditableProperties(Target);
		TArray<TPair<FProperty*, FDefaultConstructedPropertyElement>> Values;
		for (const TPair<FString, FString>& Pair : Properties)
		{
			FProperty* const* Property = EditableProperties.FindByPredicate([&Pair](const FProperty* Candidate) { return Candidate->GetName() == Pair.Key; });
			if (!Property)
			{
				TArray<FString> Names;
				for (const FProperty* Candidate : EditableProperties)
				{
					Names.Add(Candidate->GetName());
				}
				RaiseError(ErrorCode::NotFound, *Pair.Key, FString::Printf(TEXT("No editable property '%s' on %s. Properties: %s."), *Pair.Key, *Target.Description, *JoinNames(Names)));
				return false;
			}
			void* Value = Values.Emplace_GetRef(*Property, FDefaultConstructedPropertyElement(*Property)).Value.GetObjAddress();
			if (!(*Property)->ImportText_Direct(*AssetScriptingUtils::ConvertToInternalPathsInText(Pair.Value), Value, nullptr, PPF_None))
			{
				RaiseError(ErrorCode::InvalidArgument, *Pair.Key, FString::Printf(TEXT("'%s' is not a valid %s value."), *Pair.Value, *(*Property)->GetCPPType()));
				return false;
			}
			FText FailureReason;
			FAssetData RefusedAsset;
			if (!AssetScriptingUtils::PassesAssetReferenceFilter(ReferencingAsset, **Property, Value, &FailureReason, &RefusedAsset))
			{
				RaiseError(ErrorCode::InvalidArgument, *Pair.Key, FString::Printf(TEXT("Cannot reference '%s': %s"),
					*AssetScriptingUtils::ConvertToVirtualPath(RefusedAsset.PackageName.ToString()), *FailureReason.ToString()));
				return false;
			}
			if (!ValidateValue(**Property, Value, Pair.Key))
			{
				return false;
			}
		}

		FScopedTransaction Transaction(TransactionName);
		Target.Object->Modify();
		TMap<FString, int32> ElementIndices;
		if (Target.ArrayProperty)
		{
			ElementIndices.Add(Target.ArrayProperty->GetName(), Target.ArrayIndex);
		}
		for (const TPair<FProperty*, FDefaultConstructedPropertyElement>& Value : Values)
		{
			TArray<FProperty*, TInlineAllocator<2>> PropertyChain;
			if (Target.ArrayProperty)
			{
				PropertyChain.Add(Target.ArrayProperty);
			}
			PropertyChain.Add(Value.Key);
			FScopedPropertyEdit Edit(Target.Object, PropertyChain, ElementIndices);
			Value.Key->CopyCompleteValue(Value.Key->ContainerPtrToValuePtr<void>(Target.Container), Value.Value.GetObjAddress());
		}
		return true;
	}

	bool AcceptAnyValue(const FProperty&, const void*, const FString&)
	{
		return true;
	}

	/** The Skeletal Mesh Editor the asset is open in, null if none. */
	ISkeletalMeshEditor* GetOpenEditor(UObject* Asset)
	{
		static const FName SkeletalMeshEditorName(TEXT("SkeletalMeshEditor"));
		UAssetEditorSubsystem* AssetEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		constexpr bool bFocusIfOpen = false;
		IAssetEditorInstance* Editor = AssetEditorSubsystem ? AssetEditorSubsystem->FindEditorForAsset(Asset, bFocusIfOpen) : nullptr;
		if (!Editor || Editor->GetEditorName() != SkeletalMeshEditorName)
		{
			return nullptr;
		}
		return static_cast<ISkeletalMeshEditor*>(static_cast<FAssetEditorToolkit*>(Editor));
	}

	/** GetOpenEditor, raising if the mesh is not open. */
	ISkeletalMeshEditor* FindEditor(USkeletalMesh* SkeletalMesh)
	{
		ISkeletalMeshEditor* Editor = GetOpenEditor(SkeletalMesh);
		if (!Editor)
		{
			RaiseError(ErrorCode::NotFound, TEXT("SkeletalMesh"), FString::Printf(TEXT("'%s' is not open in the Skeletal Mesh Editor."), *GetObjectPath(SkeletalMesh)));
		}
		return Editor;
	}

	/** The component previewing the mesh in the editor it is open in. Raises and returns null if the mesh is not open. */
	UDebugSkelMeshComponent* GetPreviewComponent(USkeletalMesh* SkeletalMesh)
	{
		ISkeletalMeshEditor* Editor = FindEditor(SkeletalMesh);
		UDebugSkelMeshComponent* Component = Editor ? Editor->GetPersonaToolkit()->GetPreviewMeshComponent() : nullptr;
		if (Editor && !Component)
		{
			RaiseError(ErrorCode::OperationFailed, TEXT("SkeletalMesh"), TEXT("The Skeletal Mesh Editor has no preview of the mesh."));
		}
		return Component;
	}

	/** Checks that the preview pose can be edited, as the details panel does: not when an animation Blueprint drives it. */
	bool ValidatePreviewPoseEditable(const UDebugSkelMeshComponent& Component)
	{
		if (!Component.PreviewInstance || Component.AnimScriptInstance != Component.PreviewInstance)
		{
			RaiseError(ErrorCode::OperationFailed, TEXT("SkeletalMesh"), TEXT("The preview plays an animation Blueprint, whose pose cannot be edited."));
			return false;
		}
		return true;
	}

	int32 ResolvePreviewBone(const UDebugSkelMeshComponent& Component, const FString& BoneName, const TCHAR* ArgumentName)
	{
		const int32 BoneIndex = Component.GetBoneIndex(FName(*BoneName));
		if (BoneIndex == INDEX_NONE || BoneIndex >= Component.GetNumComponentSpaceTransforms())
		{
			const USkeletalMesh* PreviewMesh = Component.GetSkeletalMeshAsset();
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("No bone '%s' in the preview. Bones: %s."), *BoneName,
				*JoinNames(PreviewMesh ? GetBoneNames(PreviewMesh->GetRefSkeleton()) : TArray<FString>())));
			return INDEX_NONE;
		}
		return BoneIndex;
	}

	/** Evaluates the preview pose now rather than when the editor ticks, so that a script reads back the edits it made. */
	void RefreshPreviewPose(UDebugSkelMeshComponent& Component)
	{
		constexpr bool bNeedsValidRootMotion = false;
		Component.TickAnimation(0.0f, bNeedsValidRootMotion);
		Component.RefreshBoneTransforms();
	}

	bool ValidateMeshReduction()
	{
		IMeshReductionManagerModule& ReductionModule = FModuleManager::Get().LoadModuleChecked<IMeshReductionManagerModule>(TEXT("MeshReductionInterface"));
		if (!ReductionModule.GetSkeletalMeshReductionInterface())
		{
			RaiseError(ErrorCode::OperationFailed, TEXT("LODCount"), TEXT("No skeletal mesh reduction is available. Enable a mesh reduction plugin."));
			return false;
		}
		return true;
	}

	/** Polls an import future, holding the source data it reads until it is done. */
	TFunction<TOptional<FString>()> MakeImportPoll(TFuture<bool>&& Future, UInterchangeSourceData* SourceData, const FString& FilePath, const FString& What)
	{
		TSharedRef<TFuture<bool>> SharedFuture = MakeShared<TFuture<bool>>(MoveTemp(Future));
		return [SharedFuture, StrongSourceData = TStrongObjectPtr<UInterchangeSourceData>(SourceData), FilePath, What]() -> TOptional<FString>
		{
			if (!SharedFuture->IsReady())
			{
				return {};
			}
			return SharedFuture->Get() ? FString() : FString::Printf(TEXT("[%s:FilePath] Could not import %s from '%s'."), ErrorCode::OperationFailed, *What, *FilePath);
		};
	}
}

// Toolset registry

void USkeletalMeshEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ToolsetRegistration = MakeUnique<UE::Toolset::FToolsetRegistration>(StaticClass());
}

void USkeletalMeshEditorSubsystem::Deinitialize()
{
	ToolsetRegistration.Reset();
	Super::Deinitialize();
}

UObject* USkeletalMeshEditorSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<USkeletalMeshEditorSubsystem>() : nullptr;
}

// Mesh

FSkeletalMeshEditorMeshInfo USkeletalMeshEditorSubsystem::GetMeshInfo(USkeletalMesh* SkeletalMesh) const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return FSkeletalMeshEditorMeshInfo();
	}
	return MakeMeshInfo(SkeletalMesh);
}

TArray<USkeletalMesh*> USkeletalMeshEditorSubsystem::ListOpenMeshes() const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (!AssetEditorSubsystem)
	{
		return {};
	}
	TArray<USkeletalMesh*> Meshes;
	for (UObject* Asset : AssetEditorSubsystem->GetAllEditedAssets())
	{
		USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(Asset);
		// An asset the user cannot see is left out, as the content browser does
		const UObject* OwningAsset = SkeletalMesh ? AssetScriptingUtils::GetOwningAsset(SkeletalMesh) : nullptr;
		constexpr bool bRequireWritable = false;
		const bool bIsVisible = !OwningAsset || AssetScriptingUtils::GetAssetAccess(*OwningAsset, bRequireWritable) == AssetScriptingUtils::EAssetAccess::Allowed;
		if (SkeletalMesh && bIsVisible && GetOpenEditor(SkeletalMesh))
		{
			Meshes.Add(SkeletalMesh);
		}
	}
	return Meshes;
}

TMap<FString, FString> USkeletalMeshEditorSubsystem::GetMeshProperties(USkeletalMesh* SkeletalMesh) const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return {};
	}
	return GetPropertyValues(MakeMeshTarget(SkeletalMesh));
}

void USkeletalMeshEditorSubsystem::SetMeshProperties(USkeletalMesh* SkeletalMesh, const TMap<FString, FString>& Properties)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return;
	}
	static const FName PhysicsAssetName(TEXT("PhysicsAsset"));
	static const FName ShadowPhysicsAssetName(TEXT("ShadowPhysicsAsset"));
	SetPropertyValues(MakeMeshTarget(SkeletalMesh), Properties, SkeletalMesh, LOCTEXT("SetMeshProperties", "Set Skeletal Mesh Properties"),
		[SkeletalMesh](const FProperty& Property, const void* Value, const FString& PropertyName)
		{
			// The physics assets have bodies on the bones of the mesh, as the editor checks when assigning one
			const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(&Property);
			UPhysicsAsset* PhysicsAsset = ObjectProperty && (Property.GetFName() == PhysicsAssetName || Property.GetFName() == ShadowPhysicsAssetName)
				? Cast<UPhysicsAsset>(ObjectProperty->GetObjectPropertyValue(Value)) : nullptr;
			if (PhysicsAsset && !USkeletalMeshEditorSubsystem::IsPhysicsAssetCompatible(SkeletalMesh, PhysicsAsset))
			{
				RaiseError(ErrorCode::InvalidArgument, *PropertyName, FString::Printf(TEXT("Physics asset '%s' has bodies on bones the mesh does not have."), *GetObjectPath(PhysicsAsset)));
				return false;
			}
			return true;
		});
}

FString USkeletalMeshEditorSubsystem::CreatePhysicsAssetAtPath(USkeletalMesh* SkeletalMesh, const FString& AssetPath, bool bAssign)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	const bool bForWrite = bAssign;
	FString PackageName;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) || !ValidateNewAssetPath(AssetPath, PackageName))
	{
		return FString();
	}
	if (SkeletalMesh->GetRefSkeleton().GetRawBoneNum() == 0)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("SkeletalMesh"), TEXT("The mesh has no bones."));
		return FString();
	}

	static const FName PhysicsAssetName(TEXT("PhysicsAsset"));
	FProperty* PhysicsAssetProperty = FindFProperty<FProperty>(USkeletalMesh::StaticClass(), PhysicsAssetName);
	check(PhysicsAssetProperty);
	const FName AssetName(*FPackageName::GetShortName(PackageName));
	// Checked before the asset exists, so that a refused reference creates nothing
	const FAssetData NewAssetData(FName(*PackageName), FName(*FPackageName::GetLongPackagePath(PackageName)), AssetName, UPhysicsAsset::StaticClass()->GetClassPathName());
	if (bAssign && !ValidateReference(SkeletalMesh, NewAssetData, TEXT("AssetPath")))
	{
		return FString();
	}

	UPackage* Package = CreatePackage(*PackageName);
	UPhysicsAsset* PhysicsAsset = NewObject<UPhysicsAsset>(Package, AssetName, RF_Public | RF_Standalone | RF_Transactional);
	FPhysAssetCreateParams CreateParams;
	FText CreationError;
	constexpr bool bSetToMesh = false;
	if (!FPhysicsAssetUtils::CreateFromSkeletalMesh(PhysicsAsset, SkeletalMesh, CreateParams, CreationError, bSetToMesh))
	{
		constexpr bool bShowConfirmation = false;
		ObjectTools::DeleteObjects({ PhysicsAsset }, bShowConfirmation);
		RaiseError(ErrorCode::OperationFailed, TEXT("SkeletalMesh"), FString::Printf(TEXT("Could not create a physics asset for the mesh: %s"), *CreationError.ToString()));
		return FString();
	}
	FAssetRegistryModule::AssetCreated(PhysicsAsset);
	PhysicsAsset->MarkPackageDirty();

	if (bAssign)
	{
		FScopedTransaction Transaction(LOCTEXT("AssignPhysicsAsset", "Assign Physics Asset"));
		SkeletalMesh->Modify();
		FScopedPropertyEdit Edit(SkeletalMesh, { PhysicsAssetProperty }, {});
		SkeletalMesh->SetPhysicsAsset(PhysicsAsset);
	}
	return GetObjectPath(PhysicsAsset);
}

// Bones

TArray<FSkeletalMeshEditorBoneInfo> USkeletalMeshEditorSubsystem::ListBones(USkeletalMesh* SkeletalMesh) const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return {};
	}
	const FReferenceSkeleton& RefSkeleton = SkeletalMesh->GetRefSkeleton();
	const TArray<FMeshBoneInfo>& BoneInfos = RefSkeleton.GetRawRefBoneInfo();
	const TArray<FTransform>& BonePoses = RefSkeleton.GetRawRefBonePose();
	TArray<FSkeletalMeshEditorBoneInfo> Bones;
	Bones.Reserve(BoneInfos.Num());
	for (int32 BoneIndex = 0; BoneIndex < BoneInfos.Num(); ++BoneIndex)
	{
		FSkeletalMeshEditorBoneInfo& Bone = Bones.AddDefaulted_GetRef();
		const int32 ParentIndex = BoneInfos[BoneIndex].ParentIndex;
		Bone.Name = BoneInfos[BoneIndex].Name.ToString();
		Bone.LocalTransform = BonePoses[BoneIndex];
		// Parents come before their children in a reference skeleton
		if (Bones.IsValidIndex(ParentIndex) && ParentIndex < BoneIndex)
		{
			Bone.ParentName = Bones[ParentIndex].Name;
			Bone.ComponentTransform = Bone.LocalTransform * Bones[ParentIndex].ComponentTransform;
		}
		else
		{
			Bone.ComponentTransform = Bone.LocalTransform;
		}
	}
	return Bones;
}

FTransform USkeletalMeshEditorSubsystem::GetReferencePoseBoneTransform(USkeletalMesh* SkeletalMesh, const FString& BoneName, bool bComponentSpace) const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) || !ValidateBone(SkeletalMesh->GetRefSkeleton(), BoneName, TEXT("BoneName")))
	{
		return FTransform::Identity;
	}
	const FReferenceSkeleton& RefSkeleton = SkeletalMesh->GetRefSkeleton();
	const int32 BoneIndex = RefSkeleton.FindRawBoneIndex(FName(*BoneName));
	return bComponentSpace ? FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, BoneIndex) : RefSkeleton.GetRawRefBonePose()[BoneIndex];
}

TArray<FString> USkeletalMeshEditorSubsystem::GetSelectedBones(USkeletalMesh* SkeletalMesh) const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return {};
	}
	ISkeletalMeshEditor* Editor = FindEditor(SkeletalMesh);
	const TSharedPtr<ISkeletalMeshEditorBinding> Binding = Editor ? Editor->GetBinding() : nullptr;
	if (!Binding)
	{
		return {};
	}
	TArray<FString> BoneNames;
	for (const FName BoneName : Binding->GetSelectedBones())
	{
		BoneNames.Add(BoneName.ToString());
	}
	return BoneNames;
}

void USkeletalMeshEditorSubsystem::SetSelectedBones(USkeletalMesh* SkeletalMesh, const TArray<FString>& BoneNames)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return;
	}
	// The editor lists the bones of the skeleton, which can have more than the mesh
	const USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
	const FReferenceSkeleton& RefSkeleton = Skeleton ? Skeleton->GetReferenceSkeleton() : SkeletalMesh->GetRefSkeleton();
	TArray<FName> Names;
	for (const FString& BoneName : BoneNames)
	{
		if (!ValidateBone(RefSkeleton, BoneName, TEXT("BoneNames")))
		{
			return;
		}
		Names.AddUnique(FName(*BoneName));
	}
	ISkeletalMeshEditor* Editor = FindEditor(SkeletalMesh);
	const TSharedPtr<ISkeletalMeshEditorBinding> Binding = Editor ? Editor->GetBinding() : nullptr;
	if (!Editor || !Binding)
	{
		return;
	}

	// As a click in the viewport: the preview scene selects the bones, and the skeleton tree and the editor modes follow
	const TSharedRef<IPersonaPreviewScene> PreviewScene = Editor->GetPersonaToolkit()->GetPreviewScene();
	if (Names.IsEmpty())
	{
		PreviewScene->DeselectAll();
		return;
	}
	PreviewScene->SetSelectedBones(Names, ESelectInfo::Direct);

	const TArray<FName> SelectedBones = Binding->GetSelectedBones();
	TArray<FString> NotSelected;
	for (const FName Name : Names)
	{
		if (!SelectedBones.Contains(Name))
		{
			NotSelected.Add(Name.ToString());
		}
	}
	if (!NotSelected.IsEmpty())
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("BoneNames"), FString::Printf(TEXT("Bones %s could not be selected. The skeleton tree filter may hide them."), *JoinNames(NotSelected)));
	}
}

// Preview pose

FTransform USkeletalMeshEditorSubsystem::GetPreviewBoneTransform(USkeletalMesh* SkeletalMesh, const FString& BoneName, bool bWorldSpace) const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	UDebugSkelMeshComponent* Component = ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) ? GetPreviewComponent(SkeletalMesh) : nullptr;
	const int32 BoneIndex = Component ? ResolvePreviewBone(*Component, BoneName, TEXT("BoneName")) : INDEX_NONE;
	if (!Component || BoneIndex == INDEX_NONE)
	{
		return FTransform::Identity;
	}
	RefreshPreviewPose(*Component);
	if (bWorldSpace)
	{
		return Component->GetBoneTransform(BoneIndex);
	}
	const TArray<FTransform>& LocalTransforms = Component->GetBoneSpaceTransforms();
	return LocalTransforms.IsValidIndex(BoneIndex) ? LocalTransforms[BoneIndex] : FTransform::Identity;
}

void USkeletalMeshEditorSubsystem::SetPreviewBoneTransform(USkeletalMesh* SkeletalMesh, const FString& BoneName, const FTransform& Transform, bool bWorldSpace)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	UDebugSkelMeshComponent* Component = ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) ? GetPreviewComponent(SkeletalMesh) : nullptr;
	if (!Component || !ValidatePreviewPoseEditable(*Component) || ResolvePreviewBone(*Component, BoneName, TEXT("BoneName")) == INDEX_NONE)
	{
		return;
	}

	// The details panel's own proxy turns the new values into the bone's modification, as when they are typed in the panel
	UBoneProxy* BoneProxy = NewObject<UBoneProxy>(GetTransientPackage(), NAME_None, RF_Transient);
	BoneProxy->SkelMeshComponent = Component;
	BoneProxy->BoneName = FName(*BoneName);
	BoneProxy->bLocalLocation = !bWorldSpace;
	BoneProxy->bLocalRotation = !bWorldSpace;
	BoneProxy->bLocalScale = !bWorldSpace;
	RefreshPreviewPose(*Component);
	BoneProxy->Tick(0.0f);

	FScopedTransaction Transaction(LOCTEXT("SetPreviewBoneTransform", "Set Preview Bone Transform"));
	Component->PreviewInstance->SetFlags(RF_Transactional);
	Component->PreviewInstance->Modify();
	static const FName LocationName = GET_MEMBER_NAME_CHECKED(UBoneProxy, Location);
	static const FName RotationName = GET_MEMBER_NAME_CHECKED(UBoneProxy, Rotation);
	static const FName ScaleName = GET_MEMBER_NAME_CHECKED(UBoneProxy, Scale);
	BoneProxy->OnPreEditChange(LocationName);
	BoneProxy->Location = Transform.GetLocation();
	BoneProxy->OnPostEditChangeProperty(LocationName);
	BoneProxy->OnPreEditChange(RotationName);
	BoneProxy->Rotation = Transform.Rotator();
	BoneProxy->OnPostEditChangeProperty(RotationName);
	BoneProxy->OnPreEditChange(ScaleName);
	BoneProxy->Scale = Transform.GetScale3D();
	BoneProxy->OnPostEditChangeProperty(ScaleName);
	RefreshPreviewPose(*Component);
}

void USkeletalMeshEditorSubsystem::ResetPreviewBoneTransforms(USkeletalMesh* SkeletalMesh, const TArray<FString>& BoneNames)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	UDebugSkelMeshComponent* Component = ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) ? GetPreviewComponent(SkeletalMesh) : nullptr;
	if (!Component || !ValidatePreviewPoseEditable(*Component))
	{
		return;
	}
	for (const FString& BoneName : BoneNames)
	{
		if (ResolvePreviewBone(*Component, BoneName, TEXT("BoneNames")) == INDEX_NONE)
		{
			return;
		}
	}

	// As the skeleton tree's Reset Bone Transforms commands
	FScopedTransaction Transaction(LOCTEXT("ResetPreviewBoneTransforms", "Reset Preview Bone Transforms"));
	UAnimPreviewInstance* PreviewInstance = Component->PreviewInstance;
	PreviewInstance->SetFlags(RF_Transactional);
	PreviewInstance->Modify();
	if (BoneNames.IsEmpty())
	{
		PreviewInstance->ResetModifiedBone();
	}
	for (const FString& BoneName : BoneNames)
	{
		const FName Name(*BoneName);
		if (PreviewInstance->FindModifiedBone(Name))
		{
			PreviewInstance->RemoveBoneModification(Name);
		}
	}
	RefreshPreviewPose(*Component);
}

// Sockets

TArray<FSkeletalMeshEditorSocketInfo> USkeletalMeshEditorSubsystem::ListSockets(USkeletalMesh* SkeletalMesh) const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return {};
	}
	TArray<FSkeletalMeshEditorSocketInfo> Sockets;
	for (const USkeletalMeshSocket* Socket : GetSockets(SkeletalMesh))
	{
		Sockets.Add(MakeSocketInfo(SkeletalMesh, *Socket));
	}
	return Sockets;
}

FSkeletalMeshEditorSocketInfo USkeletalMeshEditorSubsystem::AddSocket(USkeletalMesh* SkeletalMesh, const FString& SocketName, const FString& BoneName, const FTransform& Transform, bool bAddToSkeleton)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) || !ValidateNewName(SocketName, TEXT("SocketName")))
	{
		return FSkeletalMeshEditorSocketInfo();
	}
	USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
	if (bAddToSkeleton && (!Skeleton || !ValidateAsset(Skeleton, TEXT("bAddToSkeleton"), bForWrite)))
	{
		if (!Skeleton)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("bAddToSkeleton"), TEXT("The mesh has no skeleton."));
		}
		return FSkeletalMeshEditorSocketInfo();
	}
	if (!ValidateBone(bAddToSkeleton ? Skeleton->GetReferenceSkeleton() : SkeletalMesh->GetRefSkeleton(), BoneName, TEXT("BoneName")))
	{
		return FSkeletalMeshEditorSocketInfo();
	}
	if (SkeletalMesh->FindSocket(FName(*SocketName)))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("SocketName"), FString::Printf(TEXT("A socket named '%s' already exists."), *SocketName));
		return FSkeletalMeshEditorSocketInfo();
	}

	FScopedTransaction Transaction(LOCTEXT("AddSocket", "Add Socket"));
	USkeletalMeshSocket* Socket = nullptr;
	if (bAddToSkeleton)
	{
		ISkeletonEditorModule& SkeletonEditorModule = FModuleManager::LoadModuleChecked<ISkeletonEditorModule>(TEXT("SkeletonEditor"));
		Socket = SkeletonEditorModule.CreateEditableSkeleton(Skeleton)->AddSocket(FName(*BoneName));
		if (!Socket)
		{
			RaiseError(ErrorCode::OperationFailed, TEXT("SocketName"), TEXT("Could not add the socket to the skeleton."));
			return FSkeletalMeshEditorSocketInfo();
		}
		Socket->SetFlags(RF_Transactional);
		Socket->Modify();
		Socket->SocketName = FName(*SocketName);
	}
	else
	{
		Socket = NewObject<USkeletalMeshSocket>(SkeletalMesh, NAME_None, RF_Transactional);
		Socket->SocketName = FName(*SocketName);
		Socket->BoneName = FName(*BoneName);
		constexpr bool bAddToSkeletonToo = false;
		SkeletalMesh->AddSocket(Socket, bAddToSkeletonToo);
	}
	Socket->SetSocketLocalTransform(Transform);
	return MakeSocketInfo(SkeletalMesh, *Socket);
}

TMap<FString, FString> USkeletalMeshEditorSubsystem::GetSocketProperties(USkeletalMesh* SkeletalMesh, const FString& SocketName) const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	USkeletalMeshSocket* Socket = ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) ? ResolveSocket(SkeletalMesh, SocketName) : nullptr;
	if (!Socket)
	{
		return {};
	}
	return GetPropertyValues(MakeSocketTarget(Socket));
}

FSkeletalMeshEditorSocketInfo USkeletalMeshEditorSubsystem::SetSocketProperties(USkeletalMesh* SkeletalMesh, const FString& SocketName, const TMap<FString, FString>& Properties)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	USkeletalMeshSocket* Socket = ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) ? ResolveSocket(SkeletalMesh, SocketName) : nullptr;
	if (!Socket || !ValidateSocketForWrite(SkeletalMesh, Socket))
	{
		return FSkeletalMeshEditorSocketInfo();
	}
	const UObject* ReferencingAsset = IsOnSkeleton(SkeletalMesh, Socket) ? static_cast<const UObject*>(SkeletalMesh->GetSkeleton()) : SkeletalMesh;
	if (!SetPropertyValues(MakeSocketTarget(Socket), Properties, ReferencingAsset, LOCTEXT("SetSocketProperties", "Set Socket Properties"), AcceptAnyValue))
	{
		return FSkeletalMeshEditorSocketInfo();
	}
	return MakeSocketInfo(SkeletalMesh, *Socket);
}

FSkeletalMeshEditorSocketInfo USkeletalMeshEditorSubsystem::SetSocketBone(USkeletalMesh* SkeletalMesh, const FString& SocketName, const FString& BoneName)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	USkeletalMeshSocket* Socket = ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) ? ResolveSocket(SkeletalMesh, SocketName) : nullptr;
	if (!Socket || !ValidateSocketForWrite(SkeletalMesh, Socket))
	{
		return FSkeletalMeshEditorSocketInfo();
	}
	USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
	if (!Skeleton)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("SkeletalMesh"), TEXT("The mesh has no skeleton."));
		return FSkeletalMeshEditorSocketInfo();
	}
	if (!ValidateBone(IsOnSkeleton(SkeletalMesh, Socket) ? Skeleton->GetReferenceSkeleton() : SkeletalMesh->GetRefSkeleton(), BoneName, TEXT("BoneName")))
	{
		return FSkeletalMeshEditorSocketInfo();
	}

	FScopedTransaction Transaction(LOCTEXT("SetSocketBone", "Set Socket Bone"));
	ISkeletonEditorModule& SkeletonEditorModule = FModuleManager::LoadModuleChecked<ISkeletonEditorModule>(TEXT("SkeletonEditor"));
	constexpr bool bKeepAbsoluteLocation = false;
	SkeletonEditorModule.CreateEditableSkeleton(Skeleton)->SetSocketParent(Socket->SocketName, FName(*BoneName), SkeletalMesh, bKeepAbsoluteLocation);
	return MakeSocketInfo(SkeletalMesh, *Socket);
}

FSkeletalMeshEditorSocketInfo USkeletalMeshEditorSubsystem::SetSocketName(USkeletalMesh* SkeletalMesh, const FString& SocketName, const FString& NewName)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	USkeletalMeshSocket* Socket = ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) ? ResolveSocket(SkeletalMesh, SocketName) : nullptr;
	if (!Socket || !ValidateNewName(NewName, TEXT("NewName")))
	{
		return FSkeletalMeshEditorSocketInfo();
	}
	// A mesh socket overriding a skeleton socket is renamed with it
	USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
	if (Skeleton && Skeleton->FindSocket(Socket->SocketName) && !ValidateAsset(Skeleton, TEXT("SocketName"), bForWrite))
	{
		return FSkeletalMeshEditorSocketInfo();
	}
	if (NewName == SocketName)
	{
		return MakeSocketInfo(SkeletalMesh, *Socket);
	}
	if (SkeletalMesh->FindSocket(FName(*NewName)))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NewName"), FString::Printf(TEXT("A socket named '%s' already exists."), *NewName));
		return FSkeletalMeshEditorSocketInfo();
	}
	FScopedTransaction Transaction(LOCTEXT("SetSocketName", "Rename Socket"));
	if (!RenameSocket(SkeletalMesh, Socket->SocketName, FName(*NewName)))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("SocketName"), FString::Printf(TEXT("Could not rename socket '%s'."), *SocketName));
		return FSkeletalMeshEditorSocketInfo();
	}
	return MakeSocketInfo(SkeletalMesh, *Socket);
}

void USkeletalMeshEditorSubsystem::RemoveSockets(USkeletalMesh* SkeletalMesh, const TArray<FString>& SocketNames)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return;
	}
	USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
	TArray<FName> Names;
	for (const FString& SocketName : SocketNames)
	{
		if (!ResolveSocket(SkeletalMesh, SocketName, TEXT("SocketNames")))
		{
			return;
		}
		const FName Name(*SocketName);
		if (Skeleton && Skeleton->FindSocket(Name) && !ValidateAsset(Skeleton, TEXT("SocketNames"), bForWrite))
		{
			return;
		}
		Names.AddUnique(Name);
	}
	FScopedTransaction Transaction(LOCTEXT("RemoveSockets", "Remove Sockets"));
	for (const FName Name : Names)
	{
		RemoveSocket(SkeletalMesh, Name);
	}
}

// LODs

TArray<FSkeletalMeshEditorLODInfo> USkeletalMeshEditorSubsystem::ListLODs(USkeletalMesh* SkeletalMesh) const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return {};
	}
	TArray<FSkeletalMeshEditorLODInfo> LODs;
	for (int32 LODIndex = 0; LODIndex < SkeletalMesh->GetLODNum(); ++LODIndex)
	{
		LODs.Add(MakeLODInfo(SkeletalMesh, LODIndex));
	}
	return LODs;
}

TMap<FString, FString> USkeletalMeshEditorSubsystem::GetLODProperties(USkeletalMesh* SkeletalMesh, int32 LODIndex) const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) || !ValidateLOD(SkeletalMesh, LODIndex))
	{
		return {};
	}
	return GetPropertyValues(MakeLODTarget(SkeletalMesh, LODIndex));
}

FSkeletalMeshEditorLODInfo USkeletalMeshEditorSubsystem::SetLODProperties(USkeletalMesh* SkeletalMesh, int32 LODIndex, const TMap<FString, FString>& Properties)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) || !ValidateLOD(SkeletalMesh, LODIndex)
		|| !SetPropertyValues(MakeLODTarget(SkeletalMesh, LODIndex), Properties, SkeletalMesh, LOCTEXT("SetLODProperties", "Set Skeletal Mesh LOD Properties"), AcceptAnyValue))
	{
		return FSkeletalMeshEditorLODInfo();
	}
	return MakeLODInfo(SkeletalMesh, LODIndex);
}

USkeletalMeshEditorAsyncResult* USkeletalMeshEditorSubsystem::GenerateLODs(USkeletalMesh* SkeletalMesh, int32 LODCount)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return nullptr;
	}
	if (LODCount < 1)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("LODCount"), FString::Printf(TEXT("A mesh has at least one LOD, not %d."), LODCount));
		return nullptr;
	}
	if (!ValidateMeshReduction())
	{
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("GenerateLODs", "Generate Skeletal Mesh LODs"));
	SkeletalMesh->Modify();
	if (!FLODUtilities::RegenerateLOD(SkeletalMesh, GetTargetPlatformManagerRef().GetRunningTargetPlatform(), LODCount))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("LODCount"), TEXT("Could not generate the LODs."));
		return nullptr;
	}
	return CompleteWhenBuilt(SkeletalMesh);
}

USkeletalMeshEditorAsyncResult* USkeletalMeshEditorSubsystem::ImportLODFromFile(USkeletalMesh* SkeletalMesh, int32 LODIndex, const FString& FilePath)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return nullptr;
	}
	if (LODIndex < 1 || LODIndex > SkeletalMesh->GetLODNum())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("LODIndex"), FString::Printf(TEXT("Import LODs 1 to %d. The first LOD is the mesh itself, which is reimported."), SkeletalMesh->GetLODNum()));
		return nullptr;
	}
	if (!ValidateFilePath(FilePath))
	{
		return nullptr;
	}
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	UInterchangeSourceData* SourceData = UInterchangeManager::CreateSourceData(FilePath);
	constexpr bool bAsync = true;
	TFuture<bool> Future = UInterchangeMeshUtilities::ImportCustomLod(SkeletalMesh, LODIndex, SourceData, bAsync);
	return CompleteWhenBuilt(SkeletalMesh, MakeImportPoll(MoveTemp(Future), SourceData, FilePath, FString::Printf(TEXT("LOD %d"), LODIndex)));
}

void USkeletalMeshEditorSubsystem::RemoveLOD(USkeletalMesh* SkeletalMesh, int32 LODIndex)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) || !ValidateLOD(SkeletalMesh, LODIndex))
	{
		return;
	}
	if (LODIndex == 0)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("LODIndex"), TEXT("The first LOD cannot be removed."));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveLOD", "Remove Skeletal Mesh LOD"));
	SkeletalMesh->Modify();
	FScopedSkeletalMeshPostEditChange ScopedPostEditChange(SkeletalMesh);
	FSkeletalMeshUpdateContext UpdateContext;
	UpdateContext.SkeletalMesh = SkeletalMesh;
	FLODUtilities::RemoveLOD(UpdateContext, LODIndex);
	if (USkeletalMeshLODSettings* LODSettings = SkeletalMesh->GetLODSettings())
	{
		LODSettings->SetLODSettingsToMesh(SkeletalMesh);
	}
}

// Sections

TArray<FSkeletalMeshEditorSectionInfo> USkeletalMeshEditorSubsystem::ListSections(USkeletalMesh* SkeletalMesh, int32 LODIndex) const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) || !ValidateLOD(SkeletalMesh, LODIndex))
	{
		return {};
	}
	TArray<FSkeletalMeshEditorSectionInfo> Sections;
	if (const FSkeletalMeshLODModel* LODModel = GetLODModel(SkeletalMesh, LODIndex))
	{
		for (int32 SectionIndex : GetSectionIndices(*LODModel))
		{
			Sections.Add(MakeSectionInfo(SkeletalMesh, LODIndex, *LODModel, SectionIndex));
		}
	}
	return Sections;
}

FSkeletalMeshEditorSectionInfo USkeletalMeshEditorSubsystem::SetSectionSettings(USkeletalMesh* SkeletalMesh, int32 LODIndex, int32 SectionIndex, const FSkeletalMeshEditorSectionSettings& Settings)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	FSkeletalMeshLODModel* LODModel = ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) ? ResolveSection(SkeletalMesh, LODIndex, SectionIndex) : nullptr;
	ESkinVertexColorChannel Channel = ESkinVertexColorChannel::None;
	if (!LODModel || !ChannelFromString(Settings.RecomputeTangentsVertexMaskChannel, Channel))
	{
		return FSkeletalMeshEditorSectionInfo();
	}
	if (Settings.GenerateUpToLODIndex < INDEX_NONE)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Settings"), FString::Printf(TEXT("GenerateUpToLODIndex is INDEX_NONE or a LOD index, not %d."), Settings.GenerateUpToLODIndex));
		return FSkeletalMeshEditorSectionInfo();
	}

	FScopedTransaction Transaction(LOCTEXT("SetSectionSettings", "Set Skeletal Mesh Section Settings"));
	SkeletalMesh->Modify();
	{
		FScopedSkeletalMeshPostEditChange ScopedPostEditChange(SkeletalMesh);
		// The build makes the sections from their user data; the sections themselves are set too for the LODs it does not build
		for (int32 ChunkIndex : GetSectionChunks(*LODModel, SectionIndex))
		{
			FSkelMeshSection& Section = LODModel->Sections[ChunkIndex];
			Section.bDisabled = Settings.bDisabled;
			Section.bCastShadow = Settings.bCastShadow;
			Section.bVisibleInRayTracing = Settings.bVisibleInRayTracing;
			Section.bRecomputeTangent = Settings.bRecomputeTangent;
			Section.RecomputeTangentsVertexMaskChannel = Channel;
			Section.GenerateUpToLodIndex = Settings.GenerateUpToLODIndex;
		}
		FSkelMeshSourceSectionUserData& UserData = FSkelMeshSourceSectionUserData::GetSourceSectionUserData(LODModel->UserSectionsData, LODModel->Sections[SectionIndex]);
		UserData.bDisabled = Settings.bDisabled;
		UserData.bCastShadow = Settings.bCastShadow;
		UserData.bVisibleInRayTracing = Settings.bVisibleInRayTracing;
		UserData.bRecomputeTangent = Settings.bRecomputeTangent;
		UserData.RecomputeTangentsVertexMaskChannel = Channel;
		UserData.GenerateUpToLodIndex = Settings.GenerateUpToLODIndex;
	}
	const FSkeletalMeshLODModel* BuiltLODModel = GetLODModel(SkeletalMesh, LODIndex);
	return BuiltLODModel && BuiltLODModel->Sections.IsValidIndex(SectionIndex) ? MakeSectionInfo(SkeletalMesh, LODIndex, *BuiltLODModel, SectionIndex) : FSkeletalMeshEditorSectionInfo();
}

FSkeletalMeshEditorSectionInfo USkeletalMeshEditorSubsystem::SetSectionMaterialSlot(USkeletalMesh* SkeletalMesh, int32 LODIndex, int32 SectionIndex, const FString& MaterialSlotName)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	FSkeletalMeshLODModel* LODModel = ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) ? ResolveSection(SkeletalMesh, LODIndex, SectionIndex) : nullptr;
	const int32 SlotIndex = LODModel ? ResolveMaterialSlot(SkeletalMesh, MaterialSlotName, TEXT("MaterialSlotName")) : INDEX_NONE;
	if (SlotIndex == INDEX_NONE)
	{
		return FSkeletalMeshEditorSectionInfo();
	}

	FScopedTransaction Transaction(LOCTEXT("SetSectionMaterialSlot", "Set Skeletal Mesh Section Material Slot"));
	PersonaUtils::SetSectionMaterialSlot(SkeletalMesh, LODIndex, SectionIndex, SlotIndex);
	const FSkeletalMeshLODModel* BuiltLODModel = GetLODModel(SkeletalMesh, LODIndex);
	return BuiltLODModel && BuiltLODModel->Sections.IsValidIndex(SectionIndex) ? MakeSectionInfo(SkeletalMesh, LODIndex, *BuiltLODModel, SectionIndex) : FSkeletalMeshEditorSectionInfo();
}

// Material slots

TArray<FSkeletalMeshEditorMaterialSlotInfo> USkeletalMeshEditorSubsystem::ListMaterialSlots(USkeletalMesh* SkeletalMesh) const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return {};
	}
	TArray<FSkeletalMeshEditorMaterialSlotInfo> Slots;
	for (const FSkeletalMaterial& Material : SkeletalMesh->GetMaterials())
	{
		Slots.Add(MakeMaterialSlotInfo(Material));
	}
	return Slots;
}

FSkeletalMeshEditorMaterialSlotInfo USkeletalMeshEditorSubsystem::AddMaterialSlot(USkeletalMesh* SkeletalMesh, const FString& SlotName, const FString& MaterialPath)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) || !ValidateNewMaterialSlotName(SkeletalMesh, FName(*SlotName), INDEX_NONE, TEXT("SlotName")))
	{
		return FSkeletalMeshEditorMaterialSlotInfo();
	}
	UMaterialInterface* Material = nullptr;
	if (!MaterialPath.IsEmpty())
	{
		Material = LoadAsset<UMaterialInterface>(MaterialPath, TEXT("MaterialPath"));
		if (!Material || !ValidateReference(SkeletalMesh, Material, TEXT("MaterialPath")))
		{
			return FSkeletalMeshEditorMaterialSlotInfo();
		}
	}

	FScopedTransaction Transaction(LOCTEXT("AddMaterialSlot", "Add Material Slot"));
	SkeletalMesh->Modify();
	const FName Name(*SlotName);
	SkeletalMesh->GetMaterials().Add(FSkeletalMaterial(Material, Name, Name));
	SkeletalMesh->PostEditChange();
	return MakeMaterialSlotInfo(SkeletalMesh->GetMaterials().Last());
}

TMap<FString, FString> USkeletalMeshEditorSubsystem::GetMaterialSlotProperties(USkeletalMesh* SkeletalMesh, const FString& SlotName) const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	const int32 SlotIndex = ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) ? ResolveMaterialSlot(SkeletalMesh, SlotName) : INDEX_NONE;
	if (SlotIndex == INDEX_NONE)
	{
		return {};
	}
	return GetPropertyValues(MakeMaterialSlotTarget(SkeletalMesh, SlotIndex));
}

FSkeletalMeshEditorMaterialSlotInfo USkeletalMeshEditorSubsystem::SetMaterialSlotProperties(USkeletalMesh* SkeletalMesh, const FString& SlotName, const TMap<FString, FString>& Properties)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	const int32 SlotIndex = ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) ? ResolveMaterialSlot(SkeletalMesh, SlotName) : INDEX_NONE;
	if (SlotIndex == INDEX_NONE)
	{
		return FSkeletalMeshEditorMaterialSlotInfo();
	}
	static const FName MaterialSlotNameName = GET_MEMBER_NAME_CHECKED(FSkeletalMaterial, MaterialSlotName);
	const bool bSet = SetPropertyValues(MakeMaterialSlotTarget(SkeletalMesh, SlotIndex), Properties, SkeletalMesh, LOCTEXT("SetMaterialSlotProperties", "Set Material Slot Properties"),
		[SkeletalMesh, SlotIndex](const FProperty& Property, const void* Value, const FString& PropertyName)
		{
			return Property.GetFName() != MaterialSlotNameName || ValidateNewMaterialSlotName(SkeletalMesh, *static_cast<const FName*>(Value), SlotIndex, *PropertyName);
		});
	return bSet ? MakeMaterialSlotInfo(SkeletalMesh->GetMaterials()[SlotIndex]) : FSkeletalMeshEditorMaterialSlotInfo();
}

void USkeletalMeshEditorSubsystem::RemoveMaterialSlot(USkeletalMesh* SkeletalMesh, const FString& SlotName)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	const int32 SlotIndex = ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) ? ResolveMaterialSlot(SkeletalMesh, SlotName) : INDEX_NONE;
	if (SlotIndex == INDEX_NONE)
	{
		return;
	}
	FScopedTransaction Transaction(LOCTEXT("RemoveMaterialSlot", "Remove Material Slot"));
	PersonaUtils::RemoveMaterialSlot(SkeletalMesh, SlotIndex);
}

// Morph targets

TArray<FSkeletalMeshEditorMorphTargetInfo> USkeletalMeshEditorSubsystem::ListMorphTargets(USkeletalMesh* SkeletalMesh) const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return {};
	}
	TArray<FSkeletalMeshEditorMorphTargetInfo> MorphTargets;
	for (const UMorphTarget* MorphTarget : SkeletalMesh->GetMorphTargets())
	{
		if (!MorphTarget)
		{
			continue;
		}
		FSkeletalMeshEditorMorphTargetInfo& Info = MorphTargets.AddDefaulted_GetRef();
		Info.Name = MorphTarget->GetName();
		for (int32 LODIndex = 0; LODIndex < SkeletalMesh->GetLODNum(); ++LODIndex)
		{
			if (MorphTarget->HasDataForLOD(LODIndex))
			{
				Info.LODIndices.Add(LODIndex);
			}
		}
	}
	return MorphTargets;
}

USkeletalMeshEditorAsyncResult* USkeletalMeshEditorSubsystem::ImportMorphTargetFromFile(USkeletalMesh* SkeletalMesh, int32 LODIndex, const FString& FilePath, const FString& MorphTargetName)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) || !ValidateLOD(SkeletalMesh, LODIndex) || !ValidateNewName(MorphTargetName, TEXT("MorphTargetName"))
		|| !ValidateFilePath(FilePath))
	{
		return nullptr;
	}
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	UInterchangeSourceData* SourceData = UInterchangeManager::CreateSourceData(FilePath);
	constexpr bool bAsync = true;
	TFuture<bool> Future = UInterchangeMeshUtilities::ImportMorphTarget(SkeletalMesh, LODIndex, SourceData, bAsync, MorphTargetName);
	return CompleteWhenBuilt(SkeletalMesh, MakeImportPoll(MoveTemp(Future), SourceData, FilePath, FString::Printf(TEXT("morph target '%s'"), *MorphTargetName)));
}

void USkeletalMeshEditorSubsystem::RenameMorphTarget(USkeletalMesh* SkeletalMesh, const FString& MorphTargetName, const FString& NewName)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) || !ValidateMorphTarget(SkeletalMesh, MorphTargetName, TEXT("MorphTargetName"))
		|| !ValidateNewName(NewName, TEXT("NewName")) || NewName == MorphTargetName)
	{
		return;
	}
	if (SkeletalMesh->FindMorphTarget(FName(*NewName)) || FindObject<UObject>(SkeletalMesh, *NewName))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NewName"), FString::Printf(TEXT("The mesh already has a morph target or object named '%s'."), *NewName));
		return;
	}
	FScopedTransaction Transaction(LOCTEXT("RenameMorphTarget", "Rename Morph Target"));
	FScopedSkeletalMeshPostEditChange ScopedPostEditChange(SkeletalMesh);
	if (!SkeletalMesh->RenameMorphTarget(FName(*MorphTargetName), FName(*NewName)))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("MorphTargetName"), FString::Printf(TEXT("Could not rename morph target '%s'."), *MorphTargetName));
	}
}

void USkeletalMeshEditorSubsystem::RemoveMorphTargets(USkeletalMesh* SkeletalMesh, const TArray<FString>& MorphTargetNames)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return;
	}
	TArray<FName> Names;
	for (const FString& MorphTargetName : MorphTargetNames)
	{
		if (!ValidateMorphTarget(SkeletalMesh, MorphTargetName, TEXT("MorphTargetNames")))
		{
			return;
		}
		Names.AddUnique(FName(*MorphTargetName));
	}
	FScopedTransaction Transaction(LOCTEXT("RemoveMorphTargets", "Remove Morph Targets"));
	FScopedSkeletalMeshPostEditChange ScopedPostEditChange(SkeletalMesh);
	SkeletalMesh->RemoveMorphTargets(Names);
}

// Skin weight profiles

TArray<FSkeletalMeshEditorSkinWeightProfileInfo> USkeletalMeshEditorSubsystem::ListSkinWeightProfiles(USkeletalMesh* SkeletalMesh) const
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = false;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return {};
	}
	const FSkeletalMeshModel* Model = SkeletalMesh->GetImportedModel();
	TArray<FSkeletalMeshEditorSkinWeightProfileInfo> Profiles;
	for (const FSkinWeightProfileInfo& Profile : SkeletalMesh->GetSkinWeightProfiles())
	{
		FSkeletalMeshEditorSkinWeightProfileInfo& Info = Profiles.AddDefaulted_GetRef();
		Info.Name = Profile.Name.ToString();
		for (int32 LODIndex = 0; Model && LODIndex < Model->LODModels.Num(); ++LODIndex)
		{
			if (Model->LODModels[LODIndex].SkinWeightProfiles.Contains(Profile.Name))
			{
				Info.LODIndices.Add(LODIndex);
			}
		}
	}
	return Profiles;
}

USkeletalMeshEditorAsyncResult* USkeletalMeshEditorSubsystem::ImportSkinWeightProfileFromFile(USkeletalMesh* SkeletalMesh, int32 LODIndex, const FString& FilePath, const FString& ProfileName)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes) || !ValidateLOD(SkeletalMesh, LODIndex) || !ValidateNewName(ProfileName, TEXT("ProfileName"))
		|| !ValidateFilePath(FilePath))
	{
		return nullptr;
	}

	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	FScopedTransaction Transaction(LOCTEXT("ImportSkinWeightProfile", "Import Skin Weight Profile"));
	SkeletalMesh->Modify();
	{
		FScopedSkeletalMeshPostEditChange ScopedPostEditChange(SkeletalMesh);
		constexpr bool bIsReimport = false;
		if (!FSkinWeightsUtilities::ImportAlternateSkinWeight(SkeletalMesh, FilePath, LODIndex, FName(*ProfileName), bIsReimport))
		{
			RaiseError(ErrorCode::OperationFailed, TEXT("FilePath"), FString::Printf(TEXT("Could not import skin weights from '%s'."), *FilePath));
			return nullptr;
		}
		if (!SkeletalMesh->HasMeshDescription(LODIndex))
		{
			FLODUtilities::RegenerateDependentLODs(SkeletalMesh, LODIndex, GetTargetPlatformManagerRef().GetRunningTargetPlatform());
		}
	}
	return CompleteWhenBuilt(SkeletalMesh);
}

void USkeletalMeshEditorSubsystem::RemoveSkinWeightProfile(USkeletalMesh* SkeletalMesh, const FString& ProfileName, int32 LODIndex)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	constexpr bool bForWrite = true;
	if (!ValidateMesh(SkeletalMesh, bForWrite, BusyMeshes))
	{
		return;
	}
	const FName Name(*ProfileName);
	if (!SkeletalMesh->GetSkinWeightProfiles().ContainsByPredicate([Name](const FSkinWeightProfileInfo& Profile) { return Profile.Name == Name; }))
	{
		RaiseError(ErrorCode::NotFound, TEXT("ProfileName"), FString::Printf(TEXT("No skin weight profile '%s'. Profiles: %s."), *ProfileName, *JoinNames(GetSkinWeightProfileNames(SkeletalMesh))));
		return;
	}
	if (LODIndex != INDEX_NONE)
	{
		const FSkeletalMeshLODModel* LODModel = ValidateLOD(SkeletalMesh, LODIndex) ? GetLODModel(SkeletalMesh, LODIndex) : nullptr;
		if (!LODModel)
		{
			return;
		}
		if (!LODModel->SkinWeightProfiles.Contains(Name))
		{
			RaiseError(ErrorCode::NotFound, TEXT("LODIndex"), FString::Printf(TEXT("Skin weight profile '%s' has no weights for LOD %d."), *ProfileName, LODIndex));
			return;
		}
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveSkinWeightProfile", "Remove Skin Weight Profile"));
	SkeletalMesh->Modify();
	if (LODIndex == INDEX_NONE)
	{
		FSkinWeightProfileHelpers::RemoveSkinWeightProfile(SkeletalMesh, Name);
	}
	else
	{
		FSkinWeightProfileHelpers::RemoveSkinWeightProfileLOD(SkeletalMesh, Name, LODIndex);
	}
}

// Asynchronous calls

USkeletalMeshEditorAsyncResult* USkeletalMeshEditorSubsystem::CompleteWhenBuilt(USkeletalMesh* SkeletalMesh, TFunction<TOptional<FString>()> PollWork)
{
	using namespace UE::SkeletalMeshEditorScripting::Private;
	TStrongObjectPtr<USkeletalMeshEditorAsyncResult> Result(NewObject<USkeletalMeshEditorAsyncResult>());
	const TObjectKey<USkeletalMesh> MeshKey(SkeletalMesh);
	BusyMeshes.Add(MeshKey);

	// Returns whether the result is complete
	TFunction<bool()> TryComplete = [WeakThis = TWeakObjectPtr<USkeletalMeshEditorSubsystem>(this), WeakMesh = TWeakObjectPtr<USkeletalMesh>(SkeletalMesh), MeshKey, Result,
		PollWork = MoveTemp(PollWork), StartTime = FPlatformTime::Seconds()]() -> bool
	{
		USkeletalMesh* Mesh = WeakMesh.Get();
		TOptional<FString> Error;
		if (!Mesh)
		{
			Error = FString::Printf(TEXT("[%s:SkeletalMesh] The mesh was deleted."), ErrorCode::OperationFailed);
		}
		else if (FPlatformTime::Seconds() - StartTime > AsyncTimeoutSeconds)
		{
			Error = FString::Printf(TEXT("[%s:SkeletalMesh] The edit did not complete in %.0f seconds."), ErrorCode::OperationFailed, AsyncTimeoutSeconds);
		}
		else
		{
			Error = PollWork ? PollWork() : TOptional<FString>(FString());
			if (!Error.IsSet() || Mesh->IsCompiling())
			{
				return false;
			}
		}

		if (USkeletalMeshEditorSubsystem* This = WeakThis.Get())
		{
			This->BusyMeshes.Remove(MeshKey);
		}
		if (Error->IsEmpty())
		{
			Result->SetValue(MakeMeshInfo(Mesh));
		}
		else
		{
			Result->SetError(Error.GetValue());
		}
		return true;
	};

	if (!TryComplete())
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([TryComplete = MoveTemp(TryComplete)](float) mutable
		{
			return !TryComplete();
		}));
	}
	return Result.Get();
}

#undef LOCTEXT_NAMESPACE
