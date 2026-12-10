// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

#include "BindingPropertyUtils.h"
#include "Chooser.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"

/**
 * Chooser-side half of the stale-function-reference fixup: UAF assets re-stamp legacy variant Guids onto identity Guids on load
 * (ReStampStaleFunctionReferencesOnLoad), but chooser tables are not UAF assets, so the references in their column/result
 * instanced data kept the stale Guid. Hook the same walk onto chooser table loads.
 */
class FUAFChooserUncookedOnlyModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		AssetLoadedHandle = FCoreUObjectDelegates::OnAssetLoaded.AddRaw(this, &FUAFChooserUncookedOnlyModule::HandleAssetLoaded);
	}

	virtual void ShutdownModule() override
	{
		if (AssetLoadedHandle.IsValid())
		{
			FCoreUObjectDelegates::OnAssetLoaded.Remove(AssetLoadedHandle);
			AssetLoadedHandle.Reset();
		}
	}

private:
	void HandleAssetLoaded(UObject* InAsset)
	{
		UChooserTable* ChooserTable = Cast<UChooserTable>(InAsset);
		if (ChooserTable == nullptr)
		{
			return;
		}

		// Covers standalone references and references inside bindings, through the instanced structs choosers store columns in.
		UE::UAF::UncookedOnly::BindingPropertyUtils::ReStampStaleFunctionReferences(*ChooserTable);

		// Nested choosers are owned objects: the property walk steps over object references and no asset-loaded event fires
		// for them, so each is re-stamped here. Gathered first, then re-stamped: an ownerless reference resolves through the asset
		// registry, which runs GetAssetRegistryTags on in-memory assets, and a Control Rig node desc creates a UObject there; the
		// object hash must not be under iteration at that point (UE-399569). Runs during load, so it must not dirty the package.
		TArray<UObject*> NestedObjects;
		GetObjectsWithOuter(ChooserTable, NestedObjects, EGetObjectsFlags::IncludeNestedObjects);
		for (UObject* NestedObject : NestedObjects)
		{
			if (UChooserTable* NestedTable = Cast<UChooserTable>(NestedObject))
			{
				UE::UAF::UncookedOnly::BindingPropertyUtils::ReStampStaleFunctionReferences(*NestedTable);
			}
		}
	}

	FDelegateHandle AssetLoadedHandle;
};

IMPLEMENT_MODULE(FUAFChooserUncookedOnlyModule, UAFChooserUncookedOnly);
