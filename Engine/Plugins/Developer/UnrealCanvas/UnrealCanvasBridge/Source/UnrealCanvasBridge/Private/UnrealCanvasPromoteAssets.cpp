// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasPromoteAssets.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "Internationalization/Text.h"
#include "JsonDomBuilder.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasExternalNames.h"
#include "Misc/PackageName.h"
#include "ModelContextProtocolToolResults.h"
#include "Modules/ModuleManager.h"
#include "ObjectTools.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/ArchiveReplaceObjectRef.h"
#include "Serialization/ArchiveUObject.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/UnrealType.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"

namespace UE::UnrealCanvasBridge::PromoteAssets
{
	namespace Private
	{
		bool ReadPaths(const FJsonObject& Params, const TCHAR* Field, TArray<FString>& OutPaths, FString& OutError)
		{
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			if (!Params.TryGetArrayField(Field, Values))
			{
				OutError = FString::Printf(TEXT("%s must be a list of paths."), Field);
				return false;
			}
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				FString Path;
				if (!Value.IsValid() || !Value->TryGetString(Path) || Path.TrimStartAndEnd().IsEmpty())
				{
					OutError = FString::Printf(TEXT("%s must be a list of paths."), Field);
					return false;
				}
				OutPaths.Add(Path.TrimStartAndEnd());
			}
			return true;
		}

		UPackage* FindOrLoadPackage(const FString& PackageName)
		{
			UPackage* Package = FindPackage(nullptr, *PackageName);
			if (!Package && FPackageName::DoesPackageExist(PackageName))
			{
				Package = LoadPackage(nullptr, *PackageName, LOAD_None);
			}
			return Package;
		}

		/** Whether PackageName holds content, rather than classes or transient objects. */
		bool IsContentPackage(const FString& PackageName)
		{
			return !PackageName.StartsWith(TEXT("/Script/")) && !PackageName.StartsWith(TEXT("/Memory/"))
				&& PackageName != GetTransientPackage()->GetName();
		}

		/** Whether anything holds PackageName: an asset the registry knows, a package in memory, or a file. */
		bool IsTaken(const IAssetRegistry& Registry, const FString& PackageName)
		{
			TArray<FAssetData> Assets;
			Registry.GetAssetsByPackageName(FName(*PackageName), Assets, /*bIncludeOnlyOnDiskAssets*/ false);
			return !Assets.IsEmpty() || FindPackage(nullptr, *PackageName) != nullptr || FPackageName::DoesPackageExist(PackageName);
		}

		/**
		 * Walks the soft references an object holds: collects the packages they name, or rewrites the ones the
		 * replacement map names, keeping their sub-paths. IAssetTools::RenameReferencingSoftObjectPaths is not used for
		 * the rewrite because it also adds an editor-wide redirect from each source, so a soft reference to a source
		 * saved later anywhere in the session would be written as the copy.
		 */
		class FSoftPathWalker : public FArchiveUObject
		{
		public:
			FSoftPathWalker(const TMap<FTopLevelAssetPath, FTopLevelAssetPath>* InReplacements, TSet<FString>* InCollected)
				: Replacements(InReplacements)
				, Collected(InCollected)
			{
				ArIsObjectReferenceCollector = true;
				ArIsModifyingWeakAndStrongReferences = true;
				ArShouldSkipBulkData = true;
				SetIsSaving(true);
			}

			bool HasReplaced() const
			{
				return bReplaced;
			}

			virtual bool ShouldSkipProperty(const FProperty* InProperty) const override
			{
				return InProperty->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated);
			}

			using FArchiveUObject::operator<<;

			virtual FArchive& operator<<(FSoftObjectPath& Value) override
			{
				if (Value.IsNull())
				{
					return *this;
				}
				if (Collected)
				{
					Collected->Add(Value.GetLongPackageName());
				}
				if (Replacements)
				{
					if (const FTopLevelAssetPath* Replacement = Replacements->Find(Value.GetAssetPath()))
					{
						Value = FSoftObjectPath(*Replacement, Value.GetSubPathString());
						bReplaced = true;
					}
				}
				return *this;
			}

		private:
			const TMap<FTopLevelAssetPath, FTopLevelAssetPath>* Replacements;
			TSet<FString>* Collected;
			bool bReplaced = false;
		};

		/** The packages PackageName uses: the registry's (soft references too) and, for a loaded package, those its
		 *  objects reference in memory, hard and soft, which is all there is to know about a package never saved. */
		TArray<FString> DependenciesOf(const IAssetRegistry& Registry, const FString& PackageName)
		{
			TArray<FString> Dependencies;
			TArray<FName> Known;
			Registry.GetDependencies(FName(*PackageName), Known, UE::AssetRegistry::EDependencyCategory::Package);
			for (const FName Name : Known)
			{
				Dependencies.AddUnique(Name.ToString());
			}

			if (const UPackage* Package = FindPackage(nullptr, *PackageName))
			{
				TArray<UObject*> Referenced;
				FReferenceFinder Finder(Referenced, /*InOuter*/ nullptr, /*bInRequireDirectOuter*/ false,
					/*bInShouldIgnoreArchetype*/ true, /*bInSerializeRecursively*/ false, /*bInShouldIgnoreTransient*/ true);
				TArray<UObject*> Objects;
				GetObjectsWithPackage(Package, Objects, EGetObjectsFlags::IncludeNestedObjects);
				for (UObject* Object : Objects)
				{
					Finder.FindReferences(Object);
				}

				// The registry knows a saved package's soft references; only unsaved changes need the objects walked.
				// Outside the object hash iteration: serializing can make objects (a skeletal mesh finishing its build).
				TSet<FString> SoftPackages;
				if (Package->IsDirty() || !FPackageName::DoesPackageExist(PackageName))
				{
					FSoftPathWalker SoftPaths(/*InReplacements*/ nullptr, &SoftPackages);
					for (UObject* Object : Objects)
					{
						Object->Serialize(SoftPaths);
					}
				}
				for (const UObject* Object : Referenced)
				{
					const UPackage* Used = Object ? Object->GetPackage() : nullptr;
					if (Used && Used != Package)
					{
						Dependencies.AddUnique(Used->GetName());
					}
				}
				for (const FString& Used : SoftPackages)
				{
					if (Used != Package->GetName())
					{
						Dependencies.AddUnique(Used);
					}
				}
			}
			return Dependencies;
		}

		FString Refusal(const TArray<FRefusal>& Refused)
		{
			FJsonDomBuilder::FArray List;
			for (const FRefusal& Entry : Refused)
			{
				FJsonDomBuilder::FObject Item;
				Item.Set(TEXT("name"), Entry.Name);
				Item.Set(TEXT("reason"), Entry.Reason);
				List.Add(Item);
			}
			FJsonDomBuilder::FObject Result;
			Result.Set(TEXT("refused"), List);
			return Result.ToString<TCondensedJsonPrintPolicy>();
		}

		/**
		 * Copies Plan's packages, points the copies and the retargeted assets at the copies, and saves them. False, with
		 * the reason, when a copy or a save fails; what was made before stays, unsaved.
		 */
		bool Promote(const FPlan& Plan, FJsonDomBuilder::FObject& OutResult, FString& OutError)
		{
			TSet<UPackage*> PackagesRefusedToLoad;
			TMap<UObject*, UObject*> Replacements;
			TMap<FTopLevelAssetPath, FTopLevelAssetPath> SoftReplacements;
			TArray<UObject*> Copies;
			FJsonDomBuilder::FArray CopyList;

			for (const TPair<FString, FString>& Copy : Plan.Copies)
			{
				UPackage* Source = FindOrLoadPackage(Copy.Key);
				if (!Source)
				{
					continue;
				}
				Source->FullyLoad();

				// Every asset in the package, so a package holding more than one keeps them together.
				TArray<UObject*> Assets;
				GetObjectsWithPackage(Source, Assets, EGetObjectsFlags::None);
				for (UObject* Asset : Assets)
				{
					if (!Asset->IsAsset())
					{
						continue;
					}
					ObjectTools::FPackageGroupName Destination;
					Destination.PackageName = Copy.Value;
					Destination.ObjectName = Asset->GetName();
					TMap<TSoftObjectPtr<UObject>, TSoftObjectPtr<UObject>> Duplicated;
					UObject* NewAsset = ObjectTools::DuplicateSingleObject(Asset, Destination, PackagesRefusedToLoad,
						/*bPromptToOverwrite*/ false, &Duplicated);
					if (!NewAsset)
					{
						OutError = FString::Printf(TEXT("Unreal could not copy %s to %s. The copies made before it stay unsaved."),
							*Asset->GetPathName(), *Copy.Value);
						return false;
					}

					// Sub-objects too: a copy that used one of the source's sub-objects uses the copy's.
					for (const TPair<TSoftObjectPtr<UObject>, TSoftObjectPtr<UObject>>& Pair : Duplicated)
					{
						UObject* Old = Pair.Key.Get();
						UObject* New = Pair.Value.Get();
						if (Old && New)
						{
							Replacements.Add(Old, New);
						}
					}
					Replacements.Add(Asset, NewAsset);
					SoftReplacements.Add(FSoftObjectPath(Asset).GetAssetPath(), FSoftObjectPath(NewAsset).GetAssetPath());
					Copies.Add(NewAsset);

					FJsonDomBuilder::FObject Entry;
					Entry.Set(TEXT("source"), Asset->GetPathName());
					Entry.Set(TEXT("copy"), NewAsset->GetPathName());
					CopyList.Add(Entry);
				}
			}

			TArray<UObject*> Holders = Copies;
			Holders.Append(Plan.Retargets);
			TArray<UPackage*> Packages;
			for (UObject* Holder : Holders)
			{
				TArray<UObject*> Within;
				GetObjectsWithOuter(Holder, Within, EGetObjectsFlags::IncludeNestedObjects);
				Within.Add(Holder);
				bool bChanged = false;
				for (UObject* Object : Within)
				{
					const FArchiveReplaceObjectRef<UObject> Replace(Object, Replacements,
						EArchiveReplaceObjectFlags::IgnoreOuterRef | EArchiveReplaceObjectFlags::IgnoreArchetypeRef);
					FSoftPathWalker SoftPaths(&SoftReplacements, /*InCollected*/ nullptr);
					Object->Serialize(SoftPaths);
					bChanged |= Replace.GetCount() > 0 || SoftPaths.HasReplaced();
				}
				if (bChanged)
				{
					// Lets the holder rebuild what it derives from the references (a material's textures).
					Holder->PostEditChange();
					Holder->MarkPackageDirty();
				}
				Packages.AddUnique(Holder->GetPackage());
			}

			UEditorLoadingAndSavingUtils::SavePackages(Packages, /*bOnlyDirty*/ false);
			TArray<FString> Unsaved;
			for (const UPackage* Package : Packages)
			{
				if (Package->IsDirty())
				{
					Unsaved.Add(Package->GetName());
				}
			}
			if (!Unsaved.IsEmpty())
			{
				OutError = FString::Printf(TEXT("Unreal copied the assets but could not save %s (is it checked out, or read-only on disk?)."),
					*FString::Join(Unsaved, TEXT(", ")));
				return false;
			}

			FJsonDomBuilder::FArray Kept;
			for (const FString& PackageName : Plan.Kept)
			{
				Kept.Add(PackageName);
			}
			FJsonDomBuilder::FArray Retargeted;
			for (const UObject* Asset : Plan.Retargets)
			{
				Retargeted.Add(Asset->GetPathName());
			}
			OutResult.Set(TEXT("copies"), CopyList);
			OutResult.Set(TEXT("kept"), Kept);
			OutResult.Set(TEXT("retargeted"), Retargeted);
			return true;
		}
	}

	TArray<FString> DefaultFromRoots()
	{
		return { UE::UnrealCanvas::ExternalNames::ConversionCacheMountRoot, TEXT("/Temp/") };
	}

	FString NormalizeRoot(const FString& Root)
	{
		FString Normalized = Root.TrimStartAndEnd();
		if (!Normalized.StartsWith(TEXT("/")))
		{
			return FString();
		}
		if (!Normalized.EndsWith(TEXT("/")))
		{
			Normalized += TEXT("/");
		}
		// Checked as the text of a package under it: the conversion cache mounts its root on first use.
		if (Normalized.Len() < 3 || !FPackageName::IsValidTextForLongPackageName(Normalized + TEXT("X")))
		{
			return FString();
		}
		return Normalized;
	}

	FString RootOf(const FString& PackageName, TConstArrayView<FString> FromRoots)
	{
		for (const FString& Root : FromRoots)
		{
			if (PackageName.StartsWith(Root, ESearchCase::IgnoreCase))
			{
				return Root;
			}
		}
		return FString();
	}

	FString DestinationFor(const FString& PackageName, const FString& Root, const FString& Folder)
	{
		return Folder + TEXT("/") + PackageName.RightChop(Root.Len());
	}

	bool ParseRequest(const FJsonObject& Params, FRequest& OutRequest, FString& OutError)
	{
		TArray<FString> Assets;
		if (!Private::ReadPaths(Params, TEXT("Assets"), Assets, OutError))
		{
			return false;
		}
		if (Assets.IsEmpty())
		{
			OutError = TEXT("Assets must name at least one asset.");
			return false;
		}
		for (const FString& Asset : Assets)
		{
			const FString PackageName = FPackageName::ObjectPathToPackageName(FPackageName::ExportTextPathToObjectPath(Asset));
			// The text only: whether something is there is asked when planning, and the conversion cache mounts its
			// root on first use.
			if (!FPackageName::IsValidTextForLongPackageName(PackageName))
			{
				OutError = FString::Printf(TEXT("Assets: '%s' is not a package or object path."), *Asset);
				return false;
			}
			OutRequest.Packages.AddUnique(PackageName);
		}

		FString Folder;
		if (!Params.TryGetStringField(TEXT("Folder"), Folder))
		{
			OutError = TEXT("Folder is required.");
			return false;
		}
		Folder.TrimStartAndEndInline();
		Folder.RemoveFromEnd(TEXT("/"));
		FText Reason;
		if (!FPackageName::IsValidLongPackageName(Folder, /*bIncludeReadOnlyRoots*/ false, &Reason))
		{
			OutError = FString::Printf(TEXT("Folder '%s' is not a content folder Unreal can write to: %s"), *Folder, *Reason.ToString());
			return false;
		}
		OutRequest.Folder = Folder;

		TArray<FString> Roots;
		if (Params.HasField(TEXT("From")))
		{
			if (!Private::ReadPaths(Params, TEXT("From"), Roots, OutError))
			{
				return false;
			}
			if (Roots.IsEmpty())
			{
				OutError = TEXT("From must name at least one root.");
				return false;
			}
		}
		else
		{
			Roots = DefaultFromRoots();
		}
		for (const FString& Root : Roots)
		{
			const FString Normalized = NormalizeRoot(Root);
			if (Normalized.IsEmpty())
			{
				OutError = FString::Printf(TEXT("From: '%s' is not a content root such as /Temp/."), *Root);
				return false;
			}
			if (Normalized.StartsWith(TEXT("/Game/"), ESearchCase::IgnoreCase))
			{
				OutError = FString::Printf(TEXT("From: %s is under /Game/, whose content PromoteAssets never copies."), *Normalized);
				return false;
			}
			OutRequest.FromRoots.AddUnique(Normalized);
		}
		const FString FolderRoot = RootOf(OutRequest.Folder + TEXT("/"), OutRequest.FromRoots);
		if (!FolderRoot.IsEmpty())
		{
			OutError = FString::Printf(TEXT("Folder %s is under %s, which PromoteAssets copies from."), *OutRequest.Folder, *FolderRoot);
			return false;
		}

		Params.TryGetBoolField(TEXT("SaveReferencers"), OutRequest.bSaveReferencers);
		return true;
	}

	bool MakePlan(const FRequest& Request, FPlan& OutPlan, FString& OutError)
	{
		const IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TArray<FString> Queue;
		TSet<FString> Seen;
		// Each destination and the package it is planned for: two roots can hold the same path below them.
		TMap<FString, FString> Destinations;
		const auto Enqueue = [&Queue, &Seen](const FString& PackageName)
		{
			bool bAlreadySeen = false;
			Seen.Add(PackageName, &bAlreadySeen);
			if (!bAlreadySeen)
			{
				Queue.Add(PackageName);
			}
		};

		for (const FString& PackageName : Request.Packages)
		{
			UPackage* Package = Private::FindOrLoadPackage(PackageName);
			UObject* Asset = Package ? Package->FindAssetInPackage() : nullptr;
			if (!Asset)
			{
				OutError = FString::Printf(TEXT("No asset at %s."), *PackageName);
				return false;
			}
			if (!RootOf(PackageName, Request.FromRoots).IsEmpty())
			{
				Enqueue(PackageName);
				continue;
			}

			bool bUsesRoots = false;
			for (const FString& Dependency : Private::DependenciesOf(Registry, PackageName))
			{
				if (!RootOf(Dependency, Request.FromRoots).IsEmpty())
				{
					Enqueue(Dependency);
					bUsesRoots = true;
				}
			}
			if (!bUsesRoots)
			{
				OutPlan.Kept.AddUnique(PackageName);
				continue;
			}
			OutPlan.Retargets.Add(Asset);
			if (Package->IsDirty() && !Request.bSaveReferencers)
			{
				OutPlan.Refused.Add({ Asset->GetPathName(),
					TEXT("has unsaved changes, which promoting would save: save it first, or pass SaveReferencers") });
			}
		}

		for (int32 Index = 0; Index < Queue.Num(); ++Index)
		{
			if (Queue.Num() > MaxPackages)
			{
				OutError = FString::Printf(TEXT("Promoting these assets would copy more than %d packages. Promote fewer at a time."), MaxPackages);
				return false;
			}
			const FString PackageName = Queue[Index];
			const UPackage* Package = Private::FindOrLoadPackage(PackageName);
			if (!Package)
			{
				UE_LOGF(LogUnrealCanvasBridge, Warning, "[PromoteAssets] Skipped %ls, which is used but no longer there.", *PackageName);
				continue;
			}
			if (Package->ContainsMap())
			{
				OutPlan.Refused.Add({ PackageName, TEXT("is a level, which PromoteAssets does not copy") });
				continue;
			}

			const FString Destination = DestinationFor(PackageName, RootOf(PackageName, Request.FromRoots), Request.Folder);
			if (const FString* Other = Destinations.Find(Destination))
			{
				OutPlan.Refused.Add({ PackageName, FString::Printf(TEXT("would be copied to %s, as %s would: promote them in separate calls"),
					*Destination, **Other) });
				continue;
			}
			Destinations.Add(Destination, PackageName);
			OutPlan.Copies.Emplace(PackageName, Destination);
			if (Private::IsTaken(Registry, Destination))
			{
				OutPlan.Taken.Add(Destination);
			}
			for (const FString& Dependency : Private::DependenciesOf(Registry, PackageName))
			{
				if (!RootOf(Dependency, Request.FromRoots).IsEmpty())
				{
					Enqueue(Dependency);
				}
				else if (Private::IsContentPackage(Dependency))
				{
					OutPlan.Kept.AddUnique(Dependency);
				}
			}
		}
		return true;
	}
}

FString FUnrealCanvasPromoteAssetsTool::GetDescription() const
{
	return FString::Printf(TEXT(
		"Copy assets out of roots that do not last (by default the conversion cache %s and /Temp/) into Folder, "
		"with every package they use from those roots, and point the copies at each other, so nothing in Folder uses a root "
		"that goes away. Each copy keeps its path below its root (/Temp/Props/Crate goes to <Folder>/Props/Crate). A given "
		"asset outside the roots stays where it is, and its references into them move to the copies (retargeted). Content "
		"outside the roots is used where it is (kept); content under /Game is never copied. Nothing is copied when a "
		"destination is taken ({exists: [package, ...]}), or when a retargeted asset has unsaved changes and SaveReferencers "
		"is off, or a level would be copied ({refused: [{name, reason}]}). Copies and retargeted assets are saved. Returns "
		"{copies: [{source, copy}], kept, retargeted}: object paths for copies and retargeted assets, package names for "
		"kept. Refused while Play In Editor runs, and past 1000 packages."),
		UE::UnrealCanvas::ExternalNames::ConversionCacheMountRoot);
}

TSharedPtr<FJsonObject> FUnrealCanvasPromoteAssetsTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject PathItems;
	PathItems.Set(TEXT("type"), TEXT("string"));

	FJsonDomBuilder::FObject AssetsProp;
	AssetsProp.Set(TEXT("type"), TEXT("array"));
	AssetsProp.Set(TEXT("items"), PathItems);
	AssetsProp.Set(TEXT("description"), TEXT("The assets to promote, as package or object paths (or references copied from the Content Browser)."));

	FJsonDomBuilder::FObject FolderProp;
	FolderProp.Set(TEXT("type"), TEXT("string"));
	FolderProp.Set(TEXT("description"), TEXT("The content folder the copies go under, such as /Game/Characters/Hero."));

	FJsonDomBuilder::FObject FromProp;
	FromProp.Set(TEXT("type"), TEXT("array"));
	FromProp.Set(TEXT("items"), PathItems);
	FromProp.Set(TEXT("description"), FString::Printf(TEXT("The roots to copy from. Default: [\"%s\", \"/Temp/\"]. A root under /Game is refused."),
		UE::UnrealCanvas::ExternalNames::ConversionCacheMountRoot));

	FJsonDomBuilder::FObject SaveReferencersProp;
	SaveReferencersProp.Set(TEXT("type"), TEXT("boolean"));
	SaveReferencersProp.Set(TEXT("description"), TEXT("Save a retargeted asset that has unsaved changes, rather than refuse. Default: false."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("Assets"), AssetsProp);
	Properties.Set(TEXT("Folder"), FolderProp);
	Properties.Set(TEXT("From"), FromProp);
	Properties.Set(TEXT("SaveReferencers"), SaveReferencersProp);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("Assets"));
	Required.Add(TEXT("Folder"));

	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), Properties);
	Schema.Set(TEXT("required"), Required);
	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasPromoteAssetsTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& Params,
	const FResultCallback& OnComplete)
{
	using namespace UE::UnrealCanvasBridge::PromoteAssets;

	FRequest Request;
	FString Error;
	if (!Params.IsValid() || !ParseRequest(*Params, Request, Error))
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(Error.IsEmpty() ? FString(TEXT("Assets and Folder are required.")) : Error));
		return;
	}

	// On the editor's tick, as ImportAsset does: loading, copying and saving run on the game thread.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Request, OnComplete](float) -> bool
	{
		if (!GEditor || GEditor->PlayWorld)
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("Can't promote assets while Play In Editor runs.")));
			return false;
		}

		FPlan Plan;
		FString PlanError;
		if (!MakePlan(Request, Plan, PlanError))
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(PlanError));
			return false;
		}
		if (!Plan.Refused.IsEmpty())
		{
			OnComplete(UE::ModelContextProtocol::MakeTextResult(UE::UnrealCanvasBridge::PromoteAssets::Private::Refusal(Plan.Refused)));
			return false;
		}
		if (!Plan.Taken.IsEmpty())
		{
			// Nothing is replaced: a copy over an asset in use would need its referencers moved too.
			FJsonDomBuilder::FArray Taken;
			for (const FString& PackageName : Plan.Taken)
			{
				Taken.Add(PackageName);
			}
			FJsonDomBuilder::FObject Result;
			Result.Set(TEXT("exists"), Taken);
			OnComplete(UE::ModelContextProtocol::MakeTextResult(Result.ToString<TCondensedJsonPrintPolicy>()));
			return false;
		}

		FJsonDomBuilder::FObject Result;
		FString PromoteError;
		if (!UE::UnrealCanvasBridge::PromoteAssets::Private::Promote(Plan, Result, PromoteError))
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(PromoteError));
			return false;
		}
		UE_LOGF(LogUnrealCanvasBridge, Log, "[PromoteAssets] Copied %d packages into %ls and retargeted %d assets.",
			Plan.Copies.Num(), *Request.Folder, Plan.Retargets.Num());
		OnComplete(UE::ModelContextProtocol::MakeTextResult(Result.ToString<TCondensedJsonPrintPolicy>()));
		return false;
	}));
}

namespace UE::UnrealCanvasBridge
{
	void AddPromoteAssetsTools(FUnrealCanvasToolList& OutTools)
	{
		OutTools.LevelTools.Add(MakeShared<FUnrealCanvasPromoteAssetsTool>());
	}
}
