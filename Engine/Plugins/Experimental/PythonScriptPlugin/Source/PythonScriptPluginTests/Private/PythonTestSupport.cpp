// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PythonTestSupport.h"

#include "AssetRegistry/AssetData.h"
#include "ClassViewerFilter.h"
#include "ClassViewerModule.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Editor/EditorEngine.h"
#include "Modules/ModuleManager.h"
#include "UObject/SoftObjectPath.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PythonTestSupport)

namespace
{

// Rejects exactly one class.
class FRejectClassFilter : public IClassViewerFilter
{
public:
	explicit FRejectClassFilter(const UClass* InRejectedClass)
		: RejectedClass(InRejectedClass)
	{
	}

	virtual bool IsClassAllowed(const FClassViewerInitializationOptions&, const UClass* InClass, TSharedRef<FClassViewerFilterFuncs>) override
	{
		return InClass != RejectedClass;
	}

	virtual bool IsUnloadedClassAllowed(const FClassViewerInitializationOptions&, const TSharedRef<const IUnloadedBlueprintData>, TSharedRef<FClassViewerFilterFuncs>) override
	{
		return true;
	}

private:
	const UClass* RejectedClass;
};

// Stands in for "no filter registered", since FClassViewerModule has no way to unregister one.
class FAlwaysAllowClassFilter : public IClassViewerFilter
{
public:
	virtual bool IsClassAllowed(const FClassViewerInitializationOptions&, const UClass*, TSharedRef<FClassViewerFilterFuncs>) override
	{
		return true;
	}

	virtual bool IsUnloadedClassAllowed(const FClassViewerInitializationOptions&, const TSharedRef<const IUnloadedBlueprintData>, TSharedRef<FClassViewerFilterFuncs>) override
	{
		return true;
	}
};

// Refuses references to exactly one asset. The filter is asked about the asset being referenced.
class FRejectAssetReferenceFilter : public IAssetReferenceFilter
{
public:
	explicit FRejectAssetReferenceFilter(const FSoftObjectPath& InRejectedAsset)
		: RejectedAsset(InRejectedAsset)
	{
	}

	virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason = nullptr) const override
	{
		return AssetData.GetSoftObjectPath() != RejectedAsset;
	}

private:
	FSoftObjectPath RejectedAsset;
};

// What to restore in RestoreFilters. Only the first install of each filter records what was there before.
struct FInstalledFilters
{
	bool bClassFilterInstalled = false;
	TSharedPtr<IClassViewerFilter> PreviousClassFilter;

	bool bAssetFilterInstalled = false;
	UEditorEngine::FOnMakeAssetReferenceFilter PreviousAssetFilter;
};

FInstalledFilters GInstalledFilters;

}

void UPythonTestSupport::RejectClass(UClass* InClass)
{
	FClassViewerModule& ClassViewerModule = FModuleManager::LoadModuleChecked<FClassViewerModule>("ClassViewer");
	if (!GInstalledFilters.bClassFilterInstalled)
	{
		GInstalledFilters.PreviousClassFilter = ClassViewerModule.GetGlobalClassViewerFilter();
		GInstalledFilters.bClassFilterInstalled = true;
	}
	ClassViewerModule.RegisterGlobalClassViewerFilter(MakeShared<FRejectClassFilter>(InClass));
}

namespace
{

void InstallAssetFilter(const FSoftObjectPath& RejectedAsset)
{
	if (!GEditor)
	{
		return;
	}

	if (!GInstalledFilters.bAssetFilterInstalled)
	{
		GInstalledFilters.PreviousAssetFilter = GEditor->OnMakeAssetReferenceFilter();
		GInstalledFilters.bAssetFilterInstalled = true;
	}

	// The filter is made afresh for each reference that is checked
	GEditor->OnMakeAssetReferenceFilter().BindLambda([RejectedAsset](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
	{
		return MakeShared<FRejectAssetReferenceFilter>(RejectedAsset);
	});
}

}

void UPythonTestSupport::RejectAsset(UObject* InAsset)
{
	InstallAssetFilter(FSoftObjectPath(InAsset));
}

void UPythonTestSupport::RejectAssetPath(const FString& InAssetPath)
{
	InstallAssetFilter(FSoftObjectPath(InAssetPath));
}

void UPythonTestSupport::RestoreFilters()
{
	if (GInstalledFilters.bClassFilterInstalled)
	{
		FClassViewerModule& ClassViewerModule = FModuleManager::LoadModuleChecked<FClassViewerModule>("ClassViewer");
		ClassViewerModule.RegisterGlobalClassViewerFilter(
			GInstalledFilters.PreviousClassFilter.IsValid() ? GInstalledFilters.PreviousClassFilter.ToSharedRef() : MakeShared<FAlwaysAllowClassFilter>());
	}

	if (GInstalledFilters.bAssetFilterInstalled && GEditor)
	{
		GEditor->OnMakeAssetReferenceFilter() = GInstalledFilters.PreviousAssetFilter;
	}

	GInstalledFilters = FInstalledFilters();
}
