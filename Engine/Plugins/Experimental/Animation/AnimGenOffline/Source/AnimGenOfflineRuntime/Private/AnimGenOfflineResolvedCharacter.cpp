// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineResolvedCharacter.h"
#include "ReferenceSkeleton.h"
#include "Components/SceneComponent.h"
#include "Components/SkinnedMeshComponent.h"

#include "AnimGenOfflineComponentLocator.h"
#include "Containers/Map.h"
#include "UObject/UObjectGlobals.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "Misc/SecureHash.h"
#include "Misc/StringBuilder.h"
#include "Serialization/MemoryWriter.h"
#include "UObject/SoftObjectPath.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineCharacterContext"

namespace UE::AnimGenOffline
{
	namespace
	{
		struct FMeshSignature
		{
			TWeakObjectPtr<USkeleton> Skeleton;
			FGuid SkeletonGuid;
			FGuid VirtualBoneGuid;
			FString Digest;
#if WITH_EDITOR
			FDelegateHandle MeshChangedHandle;
#endif
		};

		TMap<TWeakObjectPtr<USkeletalMesh>, FMeshSignature> MeshSignatures;
#if WITH_EDITOR
		FDelegateHandle PropertyChangedHandle;
		FDelegateHandle ObjectTransactedHandle;
#endif

		void InvalidateMeshSignatures(UObject* Object)
		{
			if (!Object || (!Object->IsA<USkeletalMesh>() && !Object->IsA<USkeleton>()))
			{
				return;
			}
			for (TPair<TWeakObjectPtr<USkeletalMesh>, FMeshSignature>& Entry : MeshSignatures)
			{
				if (Entry.Key.Get() == Object || Entry.Value.Skeleton.Get() == Object)
				{
					Entry.Value.Digest.Reset();
				}
			}
		}

		const FString& GetMeshSignature(USkeletalMesh& Mesh, USkeleton& Skeleton)
		{
			FMeshSignature* Cached = MeshSignatures.Find(&Mesh);
			if (!Cached)
			{
				for (auto Iterator = MeshSignatures.CreateIterator(); Iterator; ++Iterator)
				{
					if (!Iterator.Key().IsValid())
					{
						Iterator.RemoveCurrent();
					}
				}
				Cached = &MeshSignatures.Add(&Mesh);
#if WITH_EDITOR
				const TWeakObjectPtr<USkeletalMesh> WeakMesh(&Mesh);
				Cached->MeshChangedHandle = Mesh.GetOnMeshChanged().AddLambda([WeakMesh]()
				{
					InvalidateMeshSignatures(WeakMesh.Get());
				});
#endif
			}
			if (Cached->Digest.IsEmpty() || Cached->Skeleton != &Skeleton || Cached->SkeletonGuid != Skeleton.GetGuid() || Cached->VirtualBoneGuid != Skeleton.GetVirtualBoneGuid())
			{
				Cached->Skeleton = &Skeleton;
				Cached->SkeletonGuid = Skeleton.GetGuid();
				Cached->VirtualBoneGuid = Skeleton.GetVirtualBoneGuid();
				const FReferenceSkeleton& ReferenceSkeleton = Mesh.GetRefSkeleton();
				TArray<uint8> Signature;
				Signature.Reserve(512 + ReferenceSkeleton.GetNum() * 128);
				FMemoryWriter Writer(Signature);
				FString MeshPath = FSoftObjectPath(&Mesh).ToString();
				FString SkeletonPath = FSoftObjectPath(&Skeleton).ToString();
				Writer << MeshPath << SkeletonPath;
				const TArray<FMeshBoneInfo>& Bones = ReferenceSkeleton.GetRefBoneInfo();
				const TArray<FTransform>& ReferencePose = ReferenceSkeleton.GetRefBonePose();
				FString BoneName;
				BoneName.Reserve(NAME_SIZE);
				for (int32 BoneIndex = 0; BoneIndex < Bones.Num(); ++BoneIndex)
				{
					Bones[BoneIndex].Name.ToString(BoneName);
					int32 ParentIndex = Bones[BoneIndex].ParentIndex;
					FTransform BoneTransform = ReferencePose[BoneIndex];
					Writer << BoneName << ParentIndex << BoneTransform;
				}
				FString SourceName;
				FString TargetName;
				SourceName.Reserve(NAME_SIZE);
				TargetName.Reserve(NAME_SIZE);
				for (const FVirtualBone& VirtualBone : Skeleton.GetVirtualBones())
				{
					VirtualBone.VirtualBoneName.ToString(BoneName);
					VirtualBone.SourceBoneName.ToString(SourceName);
					VirtualBone.TargetBoneName.ToString(TargetName);
					Writer << BoneName << SourceName << TargetName;
				}
				Cached->Digest = FMD5::HashBytes(Signature.GetData(), Signature.Num());
			}
			return Cached->Digest;
		}
	}

	void FAnimGenOfflineResolvedCharacter::InitializeSignatureCache()
	{
#if WITH_EDITOR
		PropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda([](UObject* Object, FPropertyChangedEvent& Event)
		{
			InvalidateMeshSignatures(Object);
		});
		ObjectTransactedHandle = FCoreUObjectDelegates::OnObjectTransacted.AddLambda([](UObject* Object, const FTransactionObjectEvent& Event)
		{
			InvalidateMeshSignatures(Object);
		});
#endif
	}

	void FAnimGenOfflineResolvedCharacter::ResetSignatureCache()
	{
#if WITH_EDITOR
		FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(PropertyChangedHandle);
		FCoreUObjectDelegates::OnObjectTransacted.Remove(ObjectTransactedHandle);
		for (const TPair<TWeakObjectPtr<USkeletalMesh>, FMeshSignature>& Entry : MeshSignatures)
		{
			if (USkeletalMesh* Mesh = Entry.Key.Get())
			{
				Mesh->GetOnMeshChanged().Remove(Entry.Value.MeshChangedHandle);
			}
		}
#endif
		MeshSignatures.Reset();
	}

	bool FAnimGenOfflineResolvedCharacter::IsSupportedFrame(const FTransform& Transform)
	{
		const FVector Scale = Transform.GetScale3D();
		return !Transform.ContainsNaN() && Transform.IsRotationNormalized() && Scale.X > UE_KINDA_SMALL_NUMBER &&
			FMath::IsNearlyEqual(Scale.X, Scale.Y) && FMath::IsNearlyEqual(Scale.X, Scale.Z);
	}

	bool FAnimGenOfflineResolvedCharacter::Inspect(AActor& InActor, const FAnimGenOfflineComponentLocator& Locator, FAnimGenOfflineResolvedCharacter& OutContext, FText& OutError)
	{
		OutContext = FAnimGenOfflineResolvedCharacter();
		OutError = FText::GetEmpty();
		USkeletalMeshComponent* Component = Locator.ResolveComponent(InActor);
		if (!Component)
		{
			OutError = LOCTEXT("MissingTarget", "Main Mesh no longer resolves. Add the character again and select its animation driver.");
			return false;
		}
		if (const USkinnedMeshComponent* Leader = Component->LeaderPoseComponent.Get())
		{
			OutError = FText::Format(LOCTEXT("Follower", "{0} follows {1} through Leader Pose. Select the leader as Main Mesh."),
				FText::FromName(Component->GetFName()), FText::FromName(Leader->GetFName()));
			return false;
		}
		USkeletalMesh* MeshAsset = Component->GetSkeletalMeshAsset();
		USkeleton* SkeletonAsset = MeshAsset ? MeshAsset->GetSkeleton() : nullptr;
		if (!MeshAsset || !SkeletonAsset || MeshAsset->GetRefSkeleton().GetNum() == 0)
		{
			OutError = LOCTEXT("MissingMesh", "Main Mesh needs a skeletal mesh with a skeleton after editor construction has completed.");
			return false;
		}
		const USceneComponent* RootComponent = InActor.GetRootComponent();
		if (!RootComponent)
		{
			OutError = LOCTEXT("MissingCharacterRoot", "The character needs a root component before Main Mesh can be resolved.");
			return false;
		}
		FTransform Frame = FTransform::Identity;
		const USceneComponent* CurrentComponent = Component;
		for (int32 ParentDepth = 0; CurrentComponent != RootComponent && ParentDepth < 64; ++ParentDepth)
		{
			if (!CurrentComponent)
			{
				break;
			}
			if (CurrentComponent->IsUsingAbsoluteLocation() || CurrentComponent->IsUsingAbsoluteRotation() || CurrentComponent->IsUsingAbsoluteScale())
			{
				OutError = LOCTEXT("AbsoluteMeshFrame", "Main Mesh must use a fixed relative transform within its character.");
				return false;
			}
			const USceneComponent* Parent = CurrentComponent->GetAttachParent();
			if (!Parent)
			{
				OutError = LOCTEXT("DetachedMainMesh", "Main Mesh must belong to the character's component attachment hierarchy.");
				return false;
			}
			if (!CurrentComponent->GetAttachSocketName().IsNone())
			{
				Frame = Frame * CurrentComponent->GetRelativeTransform() * Parent->GetSocketTransform(CurrentComponent->GetAttachSocketName(), RTS_Component);
			}
			else
			{
				Frame = Frame * CurrentComponent->GetRelativeTransform();
			}
			CurrentComponent = Parent;
		}
		if (CurrentComponent != RootComponent)
		{
			OutError = LOCTEXT("DetachedMainMesh", "Main Mesh must belong to the character's component attachment hierarchy.");
			return false;
		}
		if (!IsSupportedFrame(Frame) || !IsSupportedFrame(InActor.GetActorTransform()))
		{
			OutError = LOCTEXT("UnsupportedFrame", "Character transforms require positive uniform scale and a fixed Main Mesh offset.");
			return false;
		}
		OutContext.Actor = &InActor;
		OutContext.MainMesh = Component;
		OutContext.Mesh = MeshAsset;
		OutContext.Skeleton = SkeletonAsset;
		OutContext.ComponentToActor = Frame;

		TStringBuilder<256> LocatorText;
		Locator.ToString(LocatorText);
		TArray<uint8> Signature;
		Signature.Reserve(512);
		FMemoryWriter Writer(Signature);
		FString LocatorString(LocatorText.ToString());
		FString MeshSignature = GetMeshSignature(*MeshAsset, *SkeletonAsset);
		FTransform StoredFrame = Frame;
		FVector WorldScale = Frame.GetScale3D() * InActor.GetActorScale3D();
		Writer << LocatorString << MeshSignature << StoredFrame << WorldScale;
		OutContext.Identity = FMD5::HashBytes(Signature.GetData(), Signature.Num());
		return true;
	}

}

#undef LOCTEXT_NAMESPACE
