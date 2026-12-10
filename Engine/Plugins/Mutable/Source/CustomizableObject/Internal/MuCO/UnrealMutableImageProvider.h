// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Image.h"
#include "MuR/System.h"
#include "Tasks/Task.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtr.h"

class UModelResources;
class UTexture;
class USkeletalMesh;

/** Implementation of a mutable core provider for the engine resources that are application-specific: images, meshes and
 * the soft object references behind object parameters. */
class FUnrealMutableResourceProvider : public UE::Mutable::Private::FExternalResourceProvider
{
public:

	/** @param InModelResources Can be null, in which case no passthrough object is resolved. */
	CUSTOMIZABLEOBJECT_API explicit FUnrealMutableResourceProvider(const UModelResources* InModelResources);

	// UE::Mutable::Private::ExternalResourceProvider interface
	// Thread: worker
	CUSTOMIZABLEOBJECT_API virtual TTuple<UE::Tasks::FTask, TFunction<void()>> GetImageAsync(UTexture* Texture, uint8 MipmapsToSkip, bool bLoadMipTail, TFunction<void(UE::Mutable::Private::TManagedPtr<UE::Mutable::Private::FImage>, bool)>& ResultCallback) override;
	CUSTOMIZABLEOBJECT_API virtual TTuple<UE::Tasks::FTask, TFunction<void()>> GetReferencedImageAsync( int32 Id, uint8 MipmapsToSkip, TFunction<void(UE::Mutable::Private::TManagedPtr<UE::Mutable::Private::FImage>, bool)>& ResultCallback) override;
	CUSTOMIZABLEOBJECT_API virtual UE::Mutable::Private::FExtendedImageDesc GetImageDesc(UTexture* Texture) override;
	CUSTOMIZABLEOBJECT_API virtual TTuple<UE::Tasks::FTask, TFunction<void()>> GetMeshAsync(
			USkeletalMesh* SkeletalMesh, int32 BaseLODIndex, int32 BaseSectionIndex, int32 LODBias, uint8 ConversionFlags, TFunction<void(UE::Mutable::Private::TManagedPtr<UE::Mutable::Private::FMesh>, bool)>& ResultCallback) override;
	
	CUSTOMIZABLEOBJECT_API virtual TTuple<UE::Tasks::FTask, TFunction<void()>> GetSkeletalMeshAsync(
			USkeletalMesh* SkeletalMesh, int32 LODBegin, int32 LODEnd, int32 GeometryLODBegin, int32 GeometryLODEnd, uint8 ConversionFlags, TFunction<void(UE::Mutable::Private::TManagedPtr<UE::Mutable::Private::FSkeletalMesh>, bool)>& ResultCallback) override;

	CUSTOMIZABLEOBJECT_API virtual TSoftObjectPtr<UObject> GetSoftObject(uint32 Id) override;

	CUSTOMIZABLEOBJECT_API virtual UE::Tasks::TTask<TStrongObjectPtr<UObject>> LoadSoftObject(const TSoftObjectPtr<UObject>& SoftObject) override;

#if WITH_EDITOR
	void CacheRuntimeReferencedImages(const TArray<TSoftObjectPtr<UTexture2D>>& RuntimeReferencedTextures);
#endif
	
private:
	static inline const UE::Mutable::Private::FImageDesc DUMMY_IMAGE_DESC = 
			UE::Mutable::Private::FImageDesc {UE::Mutable::Private::FImageSize(32, 32), UE::Mutable::Private::EImageFormat::RGBA_UByte, UE::Mutable::Private::EImageFormat::RGBA_UByte, 1};

	/** Weak so the cache does not extend the lifetime of the loaded objects. The futures returned by LoadSoftObject hold them. */
	TMap<TSoftObjectPtr<UObject>, UE::Tasks::TTask<TWeakObjectPtr<UObject>>> LoadedObjects;

	/** This will be called if an image Id has been requested by Mutable core but it has not been provided by any provider. */
	static UE::Mutable::Private::TManagedPtr<UE::Mutable::Private::FImage> CreateDummy();
	static UE::Mutable::Private::FExtendedImageDesc CreateDummyDesc();

#if WITH_EDITOR
	TArray<TStrongObjectPtr<UTexture>> Images;
#endif

#if WITH_EDITOR
	FCriticalSection RuntimeReferencedLock;
#endif

	/** Resources of the model this provider serves. Strong because the provider outlives the update: generated meshes and
	 * textures keep it for streaming, and nothing else guarantees the CO is still alive by then. */
	TStrongObjectPtr<const UModelResources> ModelResources;
};
