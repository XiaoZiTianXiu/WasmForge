// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigRuntimeAsset.h"

#include "ControlRig.h"
#include "ModularRig.h"
#include "UObject/ObjectSaveContext.h"

#if WITH_EDITORONLY_DATA
#include "ControlRigObjectVersion.h"
#include "IControlRigModule.h"
#include "Modules/ModuleManager.h"
#include "UObject/LinkerLoad.h"
#include "UObject/ObjectResource.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/AssetData.h"
#endif

TScriptInterface<IControlRigRuntimeAssetInterface> IControlRigRuntimeAssetInterface::GetInterfaceOuter(const UObject* InObject)
{
	if (TScriptInterface<IRigVMRuntimeAssetInterface> RigVMAsset = IRigVMRuntimeAssetInterface::GetInterfaceOuter(InObject))
	{
		if (RigVMAsset.GetObject()->Implements<UControlRigRuntimeAssetInterface>())
		{
			return RigVMAsset.GetObject();
		}
	}
	return nullptr;
}

FControlRigAssetStrongReference UControlRigRuntimeAsset::GetControlRigAssetReference()
{
	FControlRigAssetStrongReference AssetReference;
	AssetReference.Set(this);
	return AssetReference;
}

UClass* UControlRigRuntimeAsset::GetRigVMHostClass() const
{
	if (ControlRigType == EControlRigType::ModularRig)
	{
		return UModularRig::StaticClass();
	}
	return UControlRig::StaticClass();
}

void UControlRigRuntimeAsset::UpdateSupportedEventNames()
{
	if (IsModularRig())
	{
		SupportedEventNames = ModularRigModel.GetSupportedEvents();
	}
	else
	{
		Super::UpdateSupportedEventNames();
	}
}

void UControlRigRuntimeAsset::PostLoad()
{
	Super::PostLoad();
}

void UControlRigRuntimeAsset::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);
	
	if(Ar.IsLoading())
	{
		ModularRigModel.UpdateCachedChildren();
		ModularRigModel.Connections.UpdateFromConnectionList();
	}
}

#if WITH_EDITORONLY_DATA
void UControlRigRuntimeAsset::InjectDynamicImportsFor(const FLinkerLoad& Linker, const FObjectExport& Export, TArray<FDynamicImport>& OutDynamicImports)
{
	// A Control Rig generated class can carry FControlRigOverrideValue overrides whose owner UStruct
	// lives in another Control Rig asset (e.g. a module's generated class). Historically the owner was
	// only referenced by a soft object path, so it was not guaranteed to be loaded by the time the
	// override deserialized - which forced a synchronous/deferred load that could deadlock (or, during
	// reinstancing, run before PostLoad and produce invalid overrides). See UE-381080.
	//
	// Here we promote those soft references into hard imports before the package's exports are
	// serialized: the loader calls this during ProcessPackageSummary (before dependency loads), so any
	// package we inject is loaded ahead of our exports. The override's owner struct then resolves
	// directly via ResolveObject() in FControlRigOverrideValue::Serialize - no deferral, no flush.
	//
	// We don't know which of the package's soft object paths point at an override owner struct, so we
	// ask the asset registry: of all soft object paths the package references, keep the ones that
	// resolve to a Control Rig asset (or its generated class) and inject those as imports.

	// Version gate: assets saved at/after OverridesStoreOwnerStructAsHardImport already record the owner
	// struct as a hard package import during reference collection (see FControlRigOverrideValue::Serialize),
	// so the loader pulls the owner package in ahead of the override via the normal import table - no
	// injection needed. This load-time path exists only for legacy assets saved before that version, which
	// carry only a soft path. The linker's custom versions are populated from the package summary
	// (FLinkerLoad::UpdateFromPackageFileSummary) before AddDynamicImports runs, so this is readable here.
	// CustomVer returns -1 when the version is absent (very old content), which is correctly below the
	// threshold and so still takes the legacy injection path.
	if (Linker.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::OverridesStoreOwnerStructAsHardImport)
	{
		return;
	}

	// Use the AssetRegistry cached by FControlRigModule at startup. This runs on async-loading / cook worker
	// threads, where FModuleManager::LoadModuleChecked is illegal (it refuses off-game-thread loads), so we
	// must not load the module here - we read the pointer the module resolved on the game thread instead.
	IControlRigModule* ControlRigModule = FModuleManager::GetModulePtr<IControlRigModule>("ControlRig");
	IAssetRegistry* AssetRegistryPtr = ControlRigModule ? ControlRigModule->GetAssetRegistry() : nullptr;
	if (AssetRegistryPtr == nullptr)
	{
		return;
	}
	IAssetRegistry& AssetRegistry = *AssetRegistryPtr;

	// Control Rig asset types that can own an override struct. We match these exactly rather than using a
	// recursive-class registry filter: FARFilter::bRecursiveClasses forces CompileFilter into a class-
	// inheritance update that upgrades the AssetRegistry's read lock to a WRITE lock
	// (GetInheritanceContextWithRequiredLock -> ReleaseReadOnlyLockAndAcquireWriteLock_USE_WITH_CAUTION),
	// which is unsafe to take on the async-loading / cook worker threads this runs on. These classes
	// have no own subclasses that act as override owners, so exact matching is equivalent here without the
	// lock hazard. The per-package lookups below (GetAssetsByPackageName) take only the read lock.
	static const FTopLevelAssetPath OwnerClassPaths[] =
	{
		FTopLevelAssetPath(TEXT("/Script/ControlRig.ControlRigRuntimeAsset")),
		FTopLevelAssetPath(TEXT("/Script/ControlRig.ControlRigBlueprintGeneratedClass")),
		FTopLevelAssetPath(TEXT("/Script/ControlRigDeveloper.ControlRigEditorAsset")),
		FTopLevelAssetPath(TEXT("/Script/ControlRigDeveloper.ControlRigBlueprint")),
	};

	// Compare against the in-memory package (LinkerRoot), not GetPackagePath(): ApplyInstancingContext has
	// already remapped SoftObjectPathList to the instanced package name by the time we run (it precedes
	// AddDynamicImports in ProcessPackageSummary), whereas GetPackagePath() still reports the original
	// on-disk name. Under PIE / level-instance / duplication those differ, so the old comparison let a
	// genuine self-reference slip through. LinkerRoot->GetFName() matches the post-fixup soft-path names.
	const FName LinkerPackageName = Linker.LinkerRoot ? Linker.LinkerRoot->GetFName() : Linker.GetPackagePath().GetPackageFName();

	// Collect the distinct packages referenced by this package's soft object paths (excluding ourselves).
	TSet<FName> CandidatePackageNames;
	for (const FSoftObjectPath& SoftObjectPath : Linker.SoftObjectPathList)
	{
		// Never inject a subobject reference (e.g. .../MR_Foo_C:Chain, a modular-rig module owner struct):
		// FDynamicImport can only name a package or a top-level object, so injecting one advertises the
		// top-level asset as an import and leaves the subobject unresolvable ("Failed import ... [private]").
		// A same-package subobject owner is resolved in-memory via ResolveObject() in the override's
		// Serialize; a cross-package one is already pulled in by importing its top-level owner. See UE-381080.
		if (SoftObjectPath.IsSubobject())
		{
			continue;
		}

		const FName CandidatePackageName = SoftObjectPath.GetAssetPath().GetPackageName();
		if (CandidatePackageName.IsNone() || CandidatePackageName == LinkerPackageName)
		{
			continue;
		}
		CandidatePackageNames.Add(CandidatePackageName);
	}

	OutDynamicImports.Reserve(OutDynamicImports.Num() + CandidatePackageNames.Num());

	// For each candidate package, look up its assets by name (exact, read-locked) and inject the ones whose
	// class is a Control Rig owner type. No CompileFilter / GetAssets / recursive-class filter is used.
	TArray<FAssetData> PackageAssets;
	for (const FName& CandidatePackageName : CandidatePackageNames)
	{
		PackageAssets.Reset();
		// bIncludeOnlyOnDiskAssets=true: we only need on-disk gathered data here, and it avoids touching
		// in-memory UObject state from a loader thread.
		AssetRegistry.GetAssetsByPackageName(CandidatePackageName, PackageAssets, /*bIncludeOnlyOnDiskAssets=*/true);

		for (const FAssetData& Asset : PackageAssets)
		{
			bool bIsOwnerClass = false;
			for (const FTopLevelAssetPath& OwnerClassPath : OwnerClassPaths)
			{
				if (Asset.AssetClassPath == OwnerClassPath)
				{
					bIsOwnerClass = true;
					break;
				}
			}

			if (!bIsOwnerClass)
			{
				continue;
			}

			FDynamicImport Import;
			Import.PackageName = Asset.PackageName;
			Import.ObjectName = *Asset.GetSoftObjectPath().GetAssetName();
			Import.ClassName = Asset.AssetClassPath.GetAssetName();
			Import.ClassPackage = Asset.AssetClassPath.GetPackageName();
			OutDynamicImports.Add(Import);
		}
	}
}
#endif

void UControlRigRuntimeAsset::PostInitProperties()
{
	Super::PostInitProperties();
	
	ExecuteContext.SetContextPublicDataStruct(FControlRigExecuteContext::StaticStruct());
}

void UControlRigRuntimeAsset::Initialize(UClass* InEditorOnlyDataClass)
{
	Super::Initialize(InEditorOnlyDataClass);
	
	ExecuteContext.SetContextPublicDataStruct(FControlRigExecuteContext::StaticStruct());
}

URigVMHost* UControlRigRuntimeAsset::InstantiateObject(UObject* InOuter, FName InName, EObjectFlags InFlags)
{
	UControlRig* Host = nullptr;
	if (ControlRigType == EControlRigType::ModularRig)
	{
		Host = NewObject<UModularRig>(InOuter, GetRigVMHostClass(), InName, InFlags);
	}
	else
	{
		Host = NewObject<UControlRig>(InOuter, GetRigVMHostClass(), InName, InFlags);
	}
	Host->GeneratedBy = TScriptInterface<IRigVMRuntimeAssetInterface>(this);
	InitializeInstance(Host);
	return Host;
}

bool UControlRigRuntimeAsset::InitializeInstance(URigVMHost* InInstance)
{
	bool bSuccess = false;
	if (UControlRig* ControlRig = Cast<UControlRig>(InInstance))
	{
		if (Super::InitializeInstance(InInstance))
		{
			if (!ControlRig->IsRigModuleInstance())
			{
				ControlRig->DynamicHierarchy->CopyHierarchy(Hierarchy);
				ControlRig->ElementKeyRedirector = FRigElementKeyRedirector(ElementKeyRedirector, ControlRig->DynamicHierarchy);
			}
			ControlRig->HierarchySettings = HierarchySettings;
			ControlRig->RigModuleSettings = RigModuleSettings;
			
			bSuccess = true;
		}
		
		if (UModularRig* ModularRig = Cast<UModularRig>(InInstance))
		{
			ModularRig->ModularRigSettings = ModularRigSettings;
			ModularRig->ModularRigModel = ModularRigModel;
		}
	}
	return bSuccess;
}

void UControlRigRuntimeAsset::PreSave(FObjectPreSaveContext ObjectSaveContext)
{
	URigVMRuntimeAsset::PreSave(ObjectSaveContext);
#if WITH_EDITORONLY_DATA
	EditorAsset->PreSave(ObjectSaveContext);
#endif
}

#if WITH_EDITOR
void UControlRigRuntimeAsset::PostTransacted(const FTransactionObjectEvent& TransactionEvent)
{
	URigVMRuntimeAsset::PostTransacted(TransactionEvent);

	if (IsValid(EditorAsset))
	{
		EditorAsset->PostTransacted(TransactionEvent);
	}	
}
#endif

void UControlRigRuntimeAsset::PostDuplicate(bool bDuplicateForPIE)
{
	URigVMRuntimeAsset::PostDuplicate(bDuplicateForPIE);
#if WITH_EDITORONLY_DATA
	EditorAsset->PostDuplicate(bDuplicateForPIE);
#endif
}

void UControlRigRuntimeAsset::PostRename(UObject* OldOuter, const FName OldName)
{
	URigVMRuntimeAsset::PostRename(OldOuter, OldName);
}
