// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/GeneratedResourceCache.h"

#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInterface.h"


namespace UE::Mutable::Private
{
	namespace
	{
		/** Look a resource up and take a strong reference to it, ignoring entries whose resource has already been collected. */
		template<typename KeyType, typename ObjectType>
		TStrongObjectPtr<ObjectType> FindAndPin(TMap<KeyType, TWeakObjectPtr<ObjectType>>& Map, const KeyType& Key)
		{
			TWeakObjectPtr<ObjectType>* Result = Map.Find(Key);
			if (!Result)
			{
				return {};
			}

			bool bWasPinSuccessful = false;
			return Result->TryPin(bWasPinSuccessful);
		}


		/** Drop every key that no longer resolves to a live resource. */
		template<typename KeyType, typename ObjectType>
		void RemoveStaleKeys(TMap<KeyType, TWeakObjectPtr<ObjectType>>& Map)
		{
			for (typename TMap<KeyType, TWeakObjectPtr<ObjectType>>::TIterator It = Map.CreateIterator(); It; ++It)
			{
				if (!It.Value().IsValid())
				{
					It.RemoveCurrent();
				}
			}
		}


		/** Drop every key that resolves to Object. */
		template<typename KeyType, typename ObjectType>
		void RemoveKeysFor(TMap<KeyType, TWeakObjectPtr<ObjectType>>& Map, const UObject* Object)
		{
			for (typename TMap<KeyType, TWeakObjectPtr<ObjectType>>::TIterator It = Map.CreateIterator(); It; ++It)
			{
				if (It.Value().Get() == Object)
				{
					It.RemoveCurrent();
				}
			}
		}
	}


	void FGeneratedResourceCache::Shrink()
	{
		for (TMap<TWeakObjectPtr<UObject>, FEntry>::TIterator It = Resources.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
				continue;
			}

			It.Value().Holders.RemoveAll([](const TWeakObjectPtr<UObject>& Holder)
				{
					return !Holder.IsValid();
				});
		}

		RemoveStaleKeys(SkeletalMeshes);
		RemoveStaleKeys(SkeletalMeshesGeometry);
		RemoveStaleKeys(Materials);
		RemoveStaleKeys(Textures);
		RemoveStaleKeys(MergedSkeletons);
	}


	void FGeneratedResourceCache::RecordChildren(FEntry& Entry, UObject* Object)
	{
		Entry.Children.Reset();

		// A material bound into a published mesh may not have been published itself, so walking the mesh is the only thing
		// that stops its textures from being patched while the mesh is still shared.
		const auto AddTextures = [&Entry](const UMaterialInterface* MaterialInterface)
			{
				const UMaterialInstance* MaterialInstance = Cast<UMaterialInstance>(MaterialInterface);
				if (!MaterialInstance)
				{
					return;
				}

				for (const FTextureParameterValue& TextureParameter : MaterialInstance->TextureParameterValues)
				{
					if (UTexture* Texture = TextureParameter.ParameterValue)
					{
						Entry.Children.Add(Texture);
					}
				}
			};

		const auto AddMaterial = [&Entry, &AddTextures](UMaterialInterface* MaterialInterface)
			{
				if (!MaterialInterface)
				{
					return;
				}

				Entry.Children.Add(MaterialInterface);
				AddTextures(MaterialInterface);
			};

		if (USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(Object))
		{
			for (const FSkeletalMaterial& SkeletalMaterial : SkeletalMesh->GetMaterials())
			{
				AddMaterial(SkeletalMaterial.MaterialInterface);
			}

			AddMaterial(SkeletalMesh->GetOverlayMaterial());
		}
		else if (UMaterialInterface* MaterialInterface = Cast<UMaterialInterface>(Object))
		{
			AddTextures(MaterialInterface);
		}
	}


	void FGeneratedResourceCache::AddHolder(UObject* Object, const TWeakObjectPtr<UObject>& Holder)
	{
		if (!Object || !Holder.IsValid())
		{
			return;
		}

		Resources.FindOrAdd(TWeakObjectPtr<UObject>(Object)).Holders.AddUnique(Holder);
	}


	TStrongObjectPtr<USkeletalMesh> FGeneratedResourceCache::FindShared(const FSkeletalMeshKey& Key, const TWeakObjectPtr<UObject>& Holder)
	{
		if (!Key.SkeletalMeshId)
		{
			return {};
		}

		UE::TScopeLock<UE::FMutex> LockGuard(Lock);

		TStrongObjectPtr<USkeletalMesh> SkeletalMesh = FindAndPin(SkeletalMeshes, Key);
		AddHolder(SkeletalMesh.Get(), Holder);

		return SkeletalMesh;
	}


	TStrongObjectPtr<USkeletalMesh> FGeneratedResourceCache::FindShared(const FGeometryKey& Key, const TWeakObjectPtr<UObject>& Holder)
	{
		if (!Key.SkeletalMeshGeometryId)
		{
			return {};
		}

		UE::TScopeLock<UE::FMutex> LockGuard(Lock);

		TStrongObjectPtr<USkeletalMesh> SkeletalMesh = FindAndPin(SkeletalMeshesGeometry, Key);
		AddHolder(SkeletalMesh.Get(), Holder);

		return SkeletalMesh;
	}


	TStrongObjectPtr<UMaterialInterface> FGeneratedResourceCache::FindShared(const FMaterialKey& Key, const TWeakObjectPtr<UObject>& Holder)
	{
		if (!Key.MaterialId)
		{
			return {};
		}

		UE::TScopeLock<UE::FMutex> LockGuard(Lock);

		TStrongObjectPtr<UMaterialInterface> Material = FindAndPin(Materials, Key);
		AddHolder(Material.Get(), Holder);

		return Material;
	}


	TStrongObjectPtr<UTexture2D> FGeneratedResourceCache::FindShared(const FTextureKey& Key, const TWeakObjectPtr<UObject>& Holder)
	{
		if (!Key.ImageId)
		{
			return {};
		}

		UE::TScopeLock<UE::FMutex> LockGuard(Lock);

		TStrongObjectPtr<UTexture2D> Texture = FindAndPin(Textures, Key);
		AddHolder(Texture.Get(), Holder);

		return Texture;
	}


	bool FGeneratedResourceCache::AcquireExclusive(UObject* Object, const TWeakObjectPtr<UObject>& Requester)
	{
		if (!Object)
		{
			return false;
		}

		UE::TScopeLock<UE::FMutex> LockGuard(Lock);

		return AcquireExclusiveInternal(*Object, Requester);
	}


	bool FGeneratedResourceCache::AcquireExclusiveInternal(UObject& Object, const TWeakObjectPtr<UObject>& Requester)
	{
		// Refuse if anything published references Object, since modifying it would change that resource for whoever is using
		// it. Scanned rather than tracked in a set: a resource must stop being pinned the moment the last published parent
		// referencing it goes away, and garbage collection provides no point at which to decrement.
		for (const TPair<TWeakObjectPtr<UObject>, FEntry>& Pair : Resources)
		{
			if (!Pair.Key.IsValid())
			{
				continue;
			}

			for (const TWeakObjectPtr<UObject>& Child : Pair.Value.Children)
			{
				if (Child.Get() == &Object)
				{
					return false;
				}
			}
		}

		if (const FEntry* Entry = Resources.Find(TWeakObjectPtr<UObject>(&Object)))
		{
			for (const TWeakObjectPtr<UObject>& Holder : Entry->Holders)
			{
				// A collected instance is not using anything, and its hold is dropped by the next Shrink.
				if (Holder.IsValid() && Holder != Requester)
				{
					return false;
				}
			}
		}

		// Dropping Object from the tables is what makes it exclusive: it stops being reachable by key, and it stops pinning
		// the resources it references, which is what lets a caller take over a material and then that material's textures.
		Resources.Remove(TWeakObjectPtr<UObject>(&Object));

		RemoveKeysFor(SkeletalMeshes, &Object);
		RemoveKeysFor(SkeletalMeshesGeometry, &Object);
		RemoveKeysFor(Materials, &Object);
		RemoveKeysFor(Textures, &Object);

		return true;
	}


	TStrongObjectPtr<USkeletalMesh> FGeneratedResourceCache::AcquireExclusive(const FGeometryKey& Key, const TWeakObjectPtr<UObject>& Requester)
	{
		if (!Key.SkeletalMeshGeometryId)
		{
			return {};
		}

		UE::TScopeLock<UE::FMutex> LockGuard(Lock);

		TStrongObjectPtr<USkeletalMesh> SkeletalMesh = FindAndPin(SkeletalMeshesGeometry, Key);

		if (!SkeletalMesh)
		{
			return {};
		}

		if (!AcquireExclusiveInternal(*SkeletalMesh.Get(), Requester))
		{
			return {};
		}

		return SkeletalMesh;
	}


	void FGeneratedResourceCache::Publish(const FSkeletalMeshKey& Key, const FGeometryKey& GeometryKey, USkeletalMesh* Value, const TManagedPtr<const FAnimClass>& PostProcessAnimClass, const TWeakObjectPtr<UObject>& Holder)
	{
		if (!Value || (!Key.SkeletalMeshId && !GeometryKey.SkeletalMeshGeometryId))
		{
			return;
		}

		UE::TScopeLock<UE::FMutex> LockGuard(Lock);

		if (Key.SkeletalMeshId)
		{
			SkeletalMeshes.Add(Key, Value);
		}

		if (GeometryKey.SkeletalMeshGeometryId)
		{
			SkeletalMeshesGeometry.Add(GeometryKey, Value);
		}

		FEntry& Entry = Resources.FindOrAdd(TWeakObjectPtr<UObject>(Value));
		Entry.Holders.AddUnique(Holder);
		Entry.PostProcessAnimClass = PostProcessAnimClass;
		RecordChildren(Entry, Value);
	}


	TManagedPtr<const FAnimClass> FGeneratedResourceCache::GetPostProcessAnimClass(const USkeletalMesh* SkeletalMesh)
	{
		UE::TScopeLock<UE::FMutex> LockGuard(Lock);

		const FEntry* Entry = Resources.Find(TWeakObjectPtr<UObject>(const_cast<USkeletalMesh*>(SkeletalMesh)));
		return Entry ? Entry->PostProcessAnimClass : nullptr;
	}


	void FGeneratedResourceCache::Publish(const FMaterialKey& Key, UMaterialInterface* Value, const TWeakObjectPtr<UObject>& Holder)
	{
		if (!Value || !Key.MaterialId)
		{
			return;
		}

		UE::TScopeLock<UE::FMutex> LockGuard(Lock);

		Materials.Add(Key, Value);

		FEntry& Entry = Resources.FindOrAdd(TWeakObjectPtr<UObject>(Value));
		Entry.Holders.AddUnique(Holder);
		RecordChildren(Entry, Value);
	}


	void FGeneratedResourceCache::Publish(const FTextureKey& Key, UTexture2D* Value, const TWeakObjectPtr<UObject>& Holder)
	{
		if (!Value || !Key.ImageId)
		{
			return;
		}

		UE::TScopeLock<UE::FMutex> LockGuard(Lock);

		Textures.Add(Key, Value);

		FEntry& Entry = Resources.FindOrAdd(TWeakObjectPtr<UObject>(Value));
		Entry.Holders.AddUnique(Holder);
		RecordChildren(Entry, Value);
	}


	void FGeneratedResourceCache::ReplaceHoldsFor(const TWeakObjectPtr<UObject>& Holder, TConstArrayView<UObject*> Objects)
	{
		UE::TScopeLock<UE::FMutex> LockGuard(Lock);

		for (TPair<TWeakObjectPtr<UObject>, FEntry>& Pair : Resources)
		{
			Pair.Value.Holders.Remove(Holder);
		}

		for (UObject* Object : Objects)
		{
			if (!Object)
			{
				continue;
			}

			// Only published resources need a holder: nobody else can reach the rest.
			if (FEntry* Entry = Resources.Find(TWeakObjectPtr<UObject>(Object)))
			{
				Entry->Holders.AddUnique(Holder);
			}
		}

		Shrink();
	}


	TStrongObjectPtr<USkeleton> FGeneratedResourceCache::FindMergedSkeleton(const TArray<FName>& SourceSkeletons)
	{
		UE::TScopeLock<UE::FMutex> LockGuard(Lock);

		return FindAndPin(MergedSkeletons, SourceSkeletons);
	}


	void FGeneratedResourceCache::PublishMergedSkeleton(const TArray<FName>& SourceSkeletons, USkeleton* Value)
	{
		if (!Value)
		{
			return;
		}

		UE::TScopeLock<UE::FMutex> LockGuard(Lock);

		MergedSkeletons.Add(SourceSkeletons, Value);
	}


	void FGeneratedResourceCache::Clear()
	{
		UE::TScopeLock<UE::FMutex> LockGuard(Lock);

		Resources.Empty();
		SkeletalMeshes.Empty();
		SkeletalMeshesGeometry.Empty();
		Materials.Empty();
		Textures.Empty();
		MergedSkeletons.Empty();
	}
}
