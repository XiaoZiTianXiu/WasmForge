// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerScriptingAccess.h"

#include "Kismet/KismetSystemLibrary.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "MovieSceneSequence.h"
#include "UObject/Stack.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetData.h"
#include "AssetScriptingUtils.h"
#include "Containers/Map.h"
#include "CoreGlobals.h"
#include "Delegates/IDelegateInstance.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Editor/EditorEngine.h"
#include "IAssetTools.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "Templates/SharedPointer.h"
#include "UObject/Class.h"
#include "UObject/Object.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"

namespace
{
	// One cached asset policy decision. The names and package flags it was taken under are kept so an asset that was
	// renamed, moved to another package, or flagged cooked since is evaluated again.
	struct FAssetAccessEntry
	{
		FName PackageName;
		FName ObjectName;
		uint32 PackageFlags = 0;
		bool bAccessible = false;
		FString Error;
	};

	// Caches the asset policy decision per asset and access mode for the current frame. It is cleared when the frame
	// advances and whenever a permission list that IAssetTools consults changes. Game thread only.
	class FAssetAccessCache
	{
	public:
		const FAssetAccessEntry* Find(const UObject& Asset, bool bRequireWritable)
		{
			BindPermissionLists();
			if (CachedFrame != GFrameCounter)
			{
				Invalidate();
				CachedFrame = GFrameCounter;
			}

			const FAssetAccessEntry* Entry = Entries[bRequireWritable ? 1 : 0].Find(TWeakObjectPtr<const UObject>(&Asset));
			if (Entry && Entry->PackageName == Asset.GetPackage()->GetFName() && Entry->ObjectName == Asset.GetFName()
				&& Entry->PackageFlags == Asset.GetPackage()->GetPackageFlags())
			{
				return Entry;
			}
			return nullptr;
		}

		void Add(const UObject& Asset, bool bRequireWritable, bool bAccessible, const FString& Error)
		{
			FAssetAccessEntry& Entry = Entries[bRequireWritable ? 1 : 0].FindOrAdd(TWeakObjectPtr<const UObject>(&Asset));
			Entry.PackageName = Asset.GetPackage()->GetFName();
			Entry.ObjectName = Asset.GetFName();
			Entry.PackageFlags = Asset.GetPackage()->GetPackageFlags();
			Entry.bAccessible = bAccessible;
			Entry.Error = Error;
		}

		void Invalidate()
		{
			Entries[0].Reset();
			Entries[1].Reset();
		}

		void Shutdown()
		{
			for (const TPair<TWeakPtr<FPathPermissionList>, FDelegateHandle>& Binding : BoundLists)
			{
				if (TSharedPtr<FPathPermissionList> List = Binding.Key.Pin())
				{
					List->OnFilterChanged().Remove(Binding.Value);
				}
			}
			BoundLists.Reset();
			bBound = false;
			Invalidate();
		}

	private:
		void BindPermissionLists()
		{
			if (bBound)
			{
				return;
			}
			bBound = true;
			IAssetTools& AssetTools = IAssetTools::Get();
			Bind(AssetTools.GetFolderPermissionList());
			Bind(AssetTools.GetWritableFolderPermissionList());
			Bind(AssetTools.GetAssetClassPathPermissionList(EAssetClassAction::ViewAsset));
		}

		void Bind(const TSharedRef<FPathPermissionList>& List)
		{
			BoundLists.Emplace(List, List->OnFilterChanged().AddRaw(this, &FAssetAccessCache::Invalidate));
		}

		TMap<TWeakObjectPtr<const UObject>, FAssetAccessEntry> Entries[2];
		TArray<TPair<TWeakPtr<FPathPermissionList>, FDelegateHandle>> BoundLists;
		uint64 CachedFrame = MAX_uint64;
		bool bBound = false;
	};

	FAssetAccessCache& GetAssetAccessCache()
	{
		static FAssetAccessCache Cache;
		return Cache;
	}

	bool ComputeAssetAccess(const UObject& Asset, bool bRequireWritable, FString& OutError)
	{
		switch (AssetScriptingUtils::GetAssetAccess(Asset, bRequireWritable))
		{
		case AssetScriptingUtils::EAssetAccess::PathNotAllowed:
			OutError = TEXT("The owning asset path is not allowed in this editor");
			return false;
		case AssetScriptingUtils::EAssetAccess::NotVisible:
			OutError = TEXT("The owning asset is not visible in this editor");
			return false;
		case AssetScriptingUtils::EAssetAccess::ReadOnly:
			OutError = TEXT("The owning asset is read-only in this editor");
			return false;
		default:
			return true;
		}
	}

	/** Checks each referenced object's access and the asset reference filter for ReferencingObject's asset, with ReferenceProperties on that referencer. */
	bool IsReferenceAllowed(const UObject* ReferencingObject, TConstArrayView<const UObject*> ReferencedObjects, EAssetReferenceFilterProperties ReferenceProperties, FString& OutError)
	{
		const UObject* ReferencingAsset = AssetScriptingUtils::GetOwningAsset(ReferencingObject);
		TSharedPtr<IAssetReferenceFilter> Filter;
		bool bMadeFilter = false;
		for (const UObject* ReferencedObject : ReferencedObjects)
		{
			const UObject* ReferencedAsset = AssetScriptingUtils::GetOwningAsset(ReferencedObject);
			if (!ReferencedAsset)
			{
				continue;
			}

			switch (AssetScriptingUtils::GetAssetAccess(*ReferencedAsset, /* bRequireWritable */ false))
			{
			case AssetScriptingUtils::EAssetAccess::PathNotAllowed:
				OutError = FString::Printf(TEXT("The path of %s is not allowed in this editor"), *ReferencedAsset->GetName());
				return false;
			case AssetScriptingUtils::EAssetAccess::NotVisible:
				OutError = FString::Printf(TEXT("%s is not visible in this editor"), *ReferencedAsset->GetName());
				return false;
			default:
				break;
			}

			if (ReferencingAsset && ReferencingAsset->GetPackage() == ReferencedAsset->GetPackage())
			{
				continue;
			}
			// Made as AssetScriptingUtils::PassesAssetReferenceFilter makes it, once for all the referenced objects.
			if (!bMadeFilter && GEditor)
			{
				FAssetReferenceFilterContext FilterContext;
				FilterContext.AddReferencingAsset(ReferencingAsset, FAssetData::ECreationFlags::None, ReferenceProperties);
				Filter = GEditor->MakeAssetReferenceFilter(FilterContext);
			}
			bMadeFilter = true;
			FText FailureReason;
			if (Filter && !Filter->PassesFilter(FAssetData(ReferencedAsset), &FailureReason))
			{
				OutError = FailureReason.IsEmpty()
					? FString::Printf(TEXT("A reference to %s is not allowed"), *ReferencedAsset->GetName())
					: FString::Printf(TEXT("A reference to %s is not allowed: %s"), *ReferencedAsset->GetName(), *FailureReason.ToString());
				return false;
			}
		}
		return true;
	}
}
#endif

namespace UE::SequencerScripting
{
	void InvalidateAssetAccessCache()
	{
#if WITH_EDITOR
		if (IsInGameThread())
		{
			GetAssetAccessCache().Invalidate();
		}
#endif
	}

	void ShutdownAssetAccessCache()
	{
#if WITH_EDITOR
		if (IsInGameThread())
		{
			GetAssetAccessCache().Shutdown();
		}
#endif
	}

	void RaiseScriptingChannelError(const FString& Message)
	{
#if !(UE_BUILD_TEST || UE_BUILD_SHIPPING) || WITH_EDITOR
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(Message);
			return;
		}
#endif
		FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Error);
	}

	bool CheckObjectAccessForScripting(const UObject* Object, bool bRequireWritable, const TCHAR* NullMessage)
	{
		if (!Object)
		{
			RaiseScriptingChannelError(NullMessage);
			return false;
		}

		FString Error;
		if (!IsObjectAccessibleForScripting(Object, bRequireWritable, Error))
		{
			RaiseScriptingChannelError(Error);
			return false;
		}
		return true;
	}

	bool CheckScriptingChannelAccess(const UMovieSceneSequence* Sequence, const UMovieSceneSection* Section, bool bRequireWritable)
	{
		if (!Sequence || !Section)
		{
			RaiseScriptingChannelError(TEXT("A live sequence and section are required for channel access"));
			return false;
		}
		const UMovieScene* MovieScene = Sequence->GetMovieScene();
		if (!MovieScene || Section->GetTypedOuter<UMovieScene>() != MovieScene)
		{
			RaiseScriptingChannelError(TEXT("The channel section does not belong to its owning sequence"));
			return false;
		}
		FString Error;
		if (!IsObjectAccessibleForScripting(Section, bRequireWritable, Error))
		{
			RaiseScriptingChannelError(Error);
			return false;
		}
		const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
		const FFrameRate TickResolution = MovieScene->GetTickResolution();
		if (DisplayRate.Numerator <= 0 || DisplayRate.Denominator <= 0 || TickResolution.Numerator <= 0 || TickResolution.Denominator <= 0)
		{
			RaiseScriptingChannelError(TEXT("The sequence display rate and tick resolution must be positive"));
			return false;
		}
		return true;
	}

	bool IsAssetAccessibleForScripting(const UObject* Object, bool bRequireWritable, FString& OutError)
	{
		OutError.Reset();
#if WITH_EDITOR
		// Runtime-created scenes and transient scripting objects have no asset policy to consult.
		const UPackage* Outermost = Object ? Object->GetOutermost() : nullptr;
		if (!Object || Outermost == GetTransientPackage())
		{
			return true;
		}
		// Reading a native type (a class, struct or enum in a /Script package) has no asset policy to consult.
		if (!bRequireWritable && Object->IsA<UField>() && FPackageName::IsScriptPackage(Outermost->GetName()))
		{
			return true;
		}

		const UObject* Asset = Object;
		while (Asset && !Asset->IsAsset())
		{
			Asset = Asset->GetOuter();
		}
		// An object in a real package that is not itself an asset (not public, or transient) is judged by its own package.
		if (!Asset)
		{
			Asset = Object;
		}

		if (!IsInGameThread())
		{
			return ComputeAssetAccess(*Asset, bRequireWritable, OutError);
		}

		FAssetAccessCache& Cache = GetAssetAccessCache();
		if (const FAssetAccessEntry* Entry = Cache.Find(*Asset, bRequireWritable))
		{
			OutError = Entry->Error;
			return Entry->bAccessible;
		}
		const bool bAccessible = ComputeAssetAccess(*Asset, bRequireWritable, OutError);
		Cache.Add(*Asset, bRequireWritable, bAccessible, OutError);
		return bAccessible;
#else
		return true;
#endif
	}

	bool IsObjectAccessibleForScripting(const UObject* Object, bool bRequireWritable, FString& OutError)
	{
		if (!IsAssetAccessibleForScripting(Object, bRequireWritable, OutError))
		{
			return false;
		}
		if (!bRequireWritable || !Object)
		{
			return true;
		}

		const UMovieSceneSection* Section = Cast<const UMovieSceneSection>(Object);
		if (!Section)
		{
			Section = Object->GetTypedOuter<UMovieSceneSection>();
		}
		if (Section && Section->IsLocked())
		{
			OutError = TEXT("The owning section is locked and read-only");
			return false;
		}

#if WITH_EDITORONLY_DATA
		const UMovieScene* MovieScene = Cast<const UMovieScene>(Object);
		if (!MovieScene)
		{
			const UMovieSceneSequence* Sequence = Cast<const UMovieSceneSequence>(Object);
			MovieScene = Sequence ? Sequence->GetMovieScene() : Object->GetTypedOuter<UMovieScene>();
		}
		if (MovieScene && MovieScene->IsReadOnly())
		{
			OutError = TEXT("The owning movie scene is read-only");
			return false;
		}
#endif
		return true;
	}

	bool IsAssetReferenceAllowedForScripting(const UObject* ReferencingObject, const UObject* ReferencedObject, FString& OutError)
	{
		return IsAssetReferenceAllowedForScripting(ReferencingObject, MakeArrayView(&ReferencedObject, 1), OutError);
	}

	bool IsAssetReferenceAllowedForScripting(const UObject* ReferencingObject, TConstArrayView<const UObject*> ReferencedObjects, FString& OutError)
	{
		OutError.Reset();
#if WITH_EDITOR
		return IsReferenceAllowed(ReferencingObject, ReferencedObjects, EAssetReferenceFilterProperties::None, OutError);
#else
		return true;
#endif
	}

	bool CheckAssetReferenceForScripting(const UObject* ReferencingObject, const UObject* ReferencedObject)
	{
		FString Error;
		if (!IsAssetReferenceAllowedForScripting(ReferencingObject, ReferencedObject, Error))
		{
			RaiseScriptingChannelError(Error);
			return false;
		}
		return true;
	}

	bool IsAnimSequenceLinkAllowedForScripting(const UObject* LevelSequence, const UObject* AnimSequence, FString& OutError)
	{
		OutError.Reset();
#if WITH_EDITOR
		const EAssetReferenceFilterProperties LinkProperties = EAssetReferenceFilterProperties::EditorOnly | EAssetReferenceFilterProperties::Soft;
		return IsReferenceAllowed(LevelSequence, MakeArrayView(&AnimSequence, 1), LinkProperties, OutError)
			&& IsReferenceAllowed(AnimSequence, MakeArrayView(&LevelSequence, 1), LinkProperties, OutError);
#else
		return true;
#endif
	}

	bool CheckAnimSequenceLinkForScripting(const UObject* LevelSequence, const UObject* AnimSequence)
	{
		FString Error;
		if (!IsAnimSequenceLinkAllowedForScripting(LevelSequence, AnimSequence, Error))
		{
			RaiseScriptingChannelError(Error);
			return false;
		}
		return true;
	}
}
