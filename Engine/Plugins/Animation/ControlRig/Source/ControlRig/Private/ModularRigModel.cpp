// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularRigModel.h"
#include "ModularRigController.h"
#include "ModularRig.h"
#include "AssetRegistry/AssetData.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ModularRigModel)

FString FRigModuleReference::GetElementPrefix() const
{
	return GetName() + FRigHierarchyModulePath::ModuleNameSuffix;
}

FRigHierarchyModulePath FRigModuleReference::GetModulePath() const
{
	if(ParentModuleName.IsNone())
	{
		if(!ParentPath_DEPRECATED.IsEmpty())
		{
			return URigHierarchy::JoinNameSpace_Deprecated(ParentPath_DEPRECATED, Name.ToString()); 
		}
	}
	else if(Model)
	{
		if(const FRigModuleReference* ParentModule = GetParentModule())
		{
			return FRigHierarchyModulePath(ParentModule->GetModulePath(), Name.ToString()); 
		}
	}
	return Name.ToString();
}

const FRigModuleReference* FRigModuleReference::GetParentModule() const
{
	if(ParentModuleName.IsNone())
	{
		if(!ParentPath_DEPRECATED.IsEmpty())
		{
			return Model->FindModuleByPath(ParentPath_DEPRECATED);
		}
	}
	else if(Model)
	{
		return Model->GetParentModule(this);
	}
	return nullptr;
}

const FRigModuleReference* FRigModuleReference::GetRootModule() const
{
	if(ParentModuleName.IsNone())
	{
		return this;
	}
	if(const FRigModuleReference* ParentModule = GetParentModule())
	{
		return ParentModule->GetRootModule();
	}
	return nullptr;
}

const FRigConnectorElement* FRigModuleReference::FindPrimaryConnector(const URigHierarchy* InHierarchy) const
{
	if(InHierarchy)
	{
		const TArray<FRigConnectorElement*>& ConnectorElements = InHierarchy->GetConnectorElements();
		for (const FRigConnectorElement* Connector : ConnectorElements)
		{
			if(Connector->IsPrimary())
			{
				const FName ModuleName = InHierarchy->GetModuleFName(Connector->GetKey());
				if(Name == ModuleName)
				{
					return Connector;
				}
			}
		}
	}
	return nullptr;
}

TArray<const FRigConnectorElement*> FRigModuleReference::FindConnectors(const URigHierarchy* InHierarchy) const
{
	TArray<const FRigConnectorElement*> Connectors;
	if(InHierarchy)
	{
		const FName MyModuleName = GetFName();
		const TArray<FRigConnectorElement*>& ConnectorElements = InHierarchy->GetConnectorElements();
		for (const FRigConnectorElement* Connector : ConnectorElements)
		{
			const FName ModuleName = InHierarchy->GetModuleFName(Connector->GetKey());
			if(!ModuleName.IsNone())
			{
				if(ModuleName == MyModuleName)
				{
					Connectors.Add(Connector);
				}
			}
		}
	}
	return Connectors;
}

void FRigModuleReference::PatchModelsOnLoad()
{
	constexpr bool bForceLoad = false;
	ResolveModuleAsset(bForceLoad);

	if (const UClass* ClassPtr = ModuleAsset.GetBlueprintClass())
	{
		if(!ConfigValues_DEPRECATED.IsEmpty())
		{
			ConfigOverrides.Reset();
			ConfigOverrides.SetUsesKeyForSubject(false);
			ConfigOverrides.Reserve(ConfigValues_DEPRECATED.Num());
			for(const TPair<FName, FString>& Pair : ConfigValues_DEPRECATED)
			{
				// Blueprint rigs only, so the variables are UPROPERTYs on the class and need no owner memory.
				ConfigOverrides.Add(FControlRigOverrideValue(Pair.Key.ToString(), ClassPtr, nullptr, Pair.Value, Name));
			}
			ConfigValues_DEPRECATED.Reset();
		}
	}

	ConvertOverridesRootedOnPropertyBag();
}

void FRigModuleReference::SetModuleAsset(const FControlRigAssetStrongReference& InModuleAsset)
{
	ModuleAsset = InModuleAsset;
	ModuleAssetPath = InModuleAsset.ToSoftObjectPath();
}

void FRigModuleReference::ResolveModuleAsset(const bool bForceLoad)
{
	if (!ModuleAsset.IsValid())
	{
		ModuleAsset = GetModuleAsset(bForceLoad);
	}

	if (ModuleAsset.IsValid())
	{
		ModuleAssetPath = ModuleAsset.ToSoftObjectPath();
	}
	else if (bForceLoad && ModuleAssetPath.IsNull())
	{
		// Unavailable, say deleted or its plugin not loaded: keep the path so the next save still names the asset
		ModuleAssetPath = GetModuleAssetPath();
	}

	// Once ModuleAsset or ModuleAssetPath names the asset the deprecated field is redundant; unforced and
	// unresolved it stays for the forced pass
	if (ModuleAsset.IsValid() || (bForceLoad && !ModuleAssetPath.IsNull()))
	{
		UE_CLOGF(!ModuleAsset.IsValid(), LogControlRig, Warning, "Module '%ls': its asset '%ls' could not be loaded.", *Name.ToString(), *ModuleAssetPath.ToString());
		ControlRigAssetReference_DEPRECATED = FControlRigAssetSoftReference();
	}
}

FControlRigAssetStrongReference FRigModuleReference::GetModuleAsset(const bool bForceLoad) const
{
	if (ModuleAsset.IsValid())
	{
		return ModuleAsset;
	}
	if (ControlRigAssetReference_DEPRECATED.IsValid())
	{
		return ControlRigAssetReference_DEPRECATED.LoadStrongReference(bForceLoad);
	}
	if (!ModuleAssetPath.IsNull())
	{
		// Only a save with the asset unavailable leaves the path on its own, so unforced is not worth a load per call
		return FControlRigAssetStrongReference(bForceLoad ? ModuleAssetPath.TryLoad() : ModuleAssetPath.ResolveObject());
	}
	return ModuleAsset;
}

FSoftObjectPath FRigModuleReference::GetModuleAssetPath() const
{
	if (ModuleAsset.IsValid())
	{
		return ModuleAsset.ToSoftObjectPath();
	}
	if (!ModuleAssetPath.IsNull())
	{
		return ModuleAssetPath;
	}
	if (ControlRigAssetReference_DEPRECATED.IsValid())
	{
		return ControlRigAssetReference_DEPRECATED.ToSoftObjectPath();
	}
	return Class_DEPRECATED.ToSoftObjectPath();
}

void FRigModuleReference::ConvertOverridesRootedOnPropertyBag()
{
	// An override written before the asset became the override root is rooted on the module's property
	// bag instead. Re-root it so it stops depending on a struct that is transient and renamed whenever
	// the variables change. Detected by shape rather than by an asset version: a converted record no
	// longer matches, so this is self-terminating and costs an already-converted module one type check
	// per override.
	if (ConfigOverrides.IsEmpty())
	{
		return;
	}

	// Conversion is opportunistic and idempotent: a module whose asset has not been migrated yet is skipped
	// here and converts on a later pass instead.
	const FControlRigAssetStrongReference& AssetReference = ModuleAsset;
	const FString& OverrideRootPath = AssetReference.GetOverrideRootPath();
	if (OverrideRootPath.IsEmpty())
	{
		// Either unresolved, or a blueprint module addressing its variables straight off the generated
		// class - nothing to re-root either way.
		return;
	}

	FControlRigOverrideContainer ConvertedOverrides;
	ConvertedOverrides.SetUsesKeyForSubject(ConfigOverrides.UsesKeyForSubject());
	ConvertedOverrides.Reserve(ConfigOverrides.Num());

	bool bConvertedAny = false;
	for (const FControlRigOverrideValue& Override : ConfigOverrides)
	{
		const FProperty* RootProperty = Override.GetRootProperty();
		const UStruct* RootOwnerStruct = RootProperty ? RootProperty->GetOwnerStruct() : nullptr;
		if (RootOwnerStruct == nullptr || !RootOwnerStruct->IsA<UPropertyBag>())
		{
			ConvertedOverrides.Add(Override);
			continue;
		}

		const FControlRigOverrideValue ConvertedOverride(OverrideRootPath + Override.GetPath(),
			AssetReference.GetOverrideOwnerStruct(), AssetReference.GetOverrideSubjectMemory(),
			Override.ToString(), Override.GetSubjectKey());

		if (ConvertedOverride.IsValid())
		{
			ConvertedOverrides.Add(ConvertedOverride);
			bConvertedAny = true;
		}
		else
		{
			// Leave it rooted on the bag: it still resolves for this session, it just does not migrate.
			UE_LOGF(LogControlRig, Warning, "Could not re-root override '%ls' onto '%ls'.",
				*Override.GetPath(), *ModuleAsset.GetPathName());
			ConvertedOverrides.Add(Override);
		}
	}

	if (bConvertedAny)
	{
		ConfigOverrides = ConvertedOverrides;
	}
}

FRigElementKeyRedirector::FKeyArray FModularRigSingleConnection::GetTargetArray() const
{
	FRigElementKeyRedirector::FKeyArray Result;
	Result.Append(Targets);
	return Result;
}

FRigElementKeyRedirector::FKeyMap FModularRigConnections::GetModuleConnectionMap(const FName& InModuleName) const
{
	const FString InModuleNameString = InModuleName.ToString();
	
	FRigElementKeyRedirector::FKeyMap Result;
	for (const FModularRigSingleConnection& Connection : ConnectionList)
	{
		const FRigHierarchyModulePath ModulePath(Connection.Connector.Name);

		// Exactly the same path (do not return connectors from child modules)
		if (ModulePath.HasModuleName(InModuleNameString))
		{
			Result.Add(FRigElementKey(ModulePath.GetElementFName(), ERigElementType::Connector), Connection.GetTargetArray());
		}
	}
	return Result;
}

void FModularRigConnections::PatchOnLoad(const TMap<FRigHierarchyModulePath, FName>* InModulePathToModuleName)
{
	for(FModularRigSingleConnection& Connection : ConnectionList)
	{
		if(Connection.Targets.IsEmpty() || !Connection.Targets[0].IsValid())
		{
			if(Connection.Target_DEPRECATED.IsValid())
			{
				Connection.Targets.Reset();
				Connection.Targets.Add(Connection.Target_DEPRECATED);
				Connection.Target_DEPRECATED.Reset();
			}
		}

		Connection.Connector.ConvertToModuleNameFormatInline(InModulePathToModuleName);
		for(FRigElementKey& Target : Connection.Targets)
		{
			Target.ConvertToModuleNameFormatInline(InModulePathToModuleName);
		}
	}
}

void FModularRigModel::PatchModelsOnLoad()
{
	bool bHasDeprecatedParentPath = false;
	for(int32 ModuleIndex = 0; ModuleIndex < Modules.Num(); ModuleIndex++)
	{
		Modules[ModuleIndex].Model = this;
		bHasDeprecatedParentPath = bHasDeprecatedParentPath || !Modules[ModuleIndex].ParentPath_DEPRECATED.IsEmpty();
		
		if (Modules[ModuleIndex].Class_DEPRECATED.IsValid() || Modules[ModuleIndex].Class_DEPRECATED.IsPending())
		{
			Modules[ModuleIndex].ControlRigAssetReference_DEPRECATED.Set(Modules[ModuleIndex].Class_DEPRECATED);
			Modules[ModuleIndex].Class_DEPRECATED = nullptr;
		}
	}
	
	if (Connections.IsEmpty())
	{
		ForEachModule([this](const FRigModuleReference* Module) -> bool
		{
			FString ElementPrefix = Module->GetElementPrefix();
			for (const TTuple<FRigElementKey, FRigElementKey>& Connection : Module->Connections_DEPRECATED)
			{
				const FString ConnectorPath = FString::Printf(TEXT("%s%s"), *ElementPrefix, *Connection.Key.Name.ToString());
				FRigElementKey ConnectorKey(*ConnectorPath, ERigElementType::Connector);
				Connections.AddConnection(ConnectorKey, {Connection.Value});
			}
			return true;
		});
	}

	// if we need to introduce a unique name list we'll have to also fill the previous module path name list
	if(bHasDeprecatedParentPath)
	{
		PreviousModulePaths.Reset();

		TArray<FString> Paths;
		TArray<FName> Names;
		Paths.Reserve(Modules.Num());
		Names.Reserve(Modules.Num());
		
		// temporarily rename all modules
		for(int32 ModuleIndex = 0; ModuleIndex < Modules.Num(); ModuleIndex++)
		{
			FRigModuleReference& Module = Modules[ModuleIndex];
			Paths.Add(Module.GetModulePath());
			Names.Add(Module.bShortNameBasedOnPath_DEPRECATED ? Module.Name : *Module.ShortName_DEPRECATED);
			Module.Name = *FString::Printf(TEXT("____TEMPORARY_MODULE_NAME_%03d"), ModuleIndex);
		}

		// start renaming it again
		for(int32 ModuleIndex = 0; ModuleIndex < Modules.Num(); ModuleIndex++)
		{
			FRigModuleReference& Module = Modules[ModuleIndex];
			Module.Name = GetController()->GetSafeNewName(Names[ModuleIndex]);
			PreviousModulePaths.Add(Paths[ModuleIndex], Module.Name);
		}

		// update the parent module name
		for(int32 ModuleIndex = 0; ModuleIndex < Modules.Num(); ModuleIndex++)
		{
			FRigModuleReference& Module = Modules[ModuleIndex];
			if(!Module.ParentPath_DEPRECATED.IsEmpty())
			{
				if (FName* ParentPath = PreviousModulePaths.Find(Module.ParentPath_DEPRECATED))
				{
					Module.ParentModuleName = *ParentPath;
					Module.ParentPath_DEPRECATED.Reset();
				}
			}
		}

		// update the module bindings
		for(int32 ModuleIndex = 0; ModuleIndex < Modules.Num(); ModuleIndex++)
		{
			FRigModuleReference& Module = Modules[ModuleIndex];
			for(TPair<FName, FString>& Binding : Module.Bindings)
			{
				FRigHierarchyModulePath BindingModulePath(Binding.Value);
				if(BindingModulePath.ConvertToModuleNameFormatInline(&PreviousModulePaths))
				{
					Binding.Value = BindingModulePath;
				}
			}
		}
	}
	UpdateCachedChildren();

	Connections.PatchOnLoad(&PreviousModulePaths);
	Connections.UpdateFromConnectionList();

	for(int32 ModuleIndex = 0; ModuleIndex < Modules.Num(); ModuleIndex++)
	{
		FRigModuleReference& Module = Modules[ModuleIndex];
		Module.PatchModelsOnLoad();
	}
}

UModularRigController* FModularRigModel::GetController(bool bCreateIfNeeded)
{
	if (bCreateIfNeeded && Controller == nullptr)
	{
		const FName SafeControllerName = *FString::Printf(TEXT("%s_ModularRig_Controller"), *GetOuter()->GetPathName());
		UModularRigController* NewController = NewObject<UModularRigController>(GetOuter(), UModularRigController::StaticClass(), SafeControllerName);
		NewController->SetModel(this);
		Controller = NewController;
	}
	return Cast<UModularRigController>(Controller);
}

void FModularRigModel::SetOuterClientHost(UObject* InOuterClientHost)
{
	OuterModelHost = InOuterClientHost;
}

void FModularRigModel::SetOuterModelHost(UObject* InOuterModelHost)
{
	OuterModelHost = InOuterModelHost;
}

void FModularRigModel::UpdateCachedChildren()
{
	TMap<FName, FRigModuleReference*> ModuleByName;
	ModuleByName.Reserve(Modules.Num());

	// also offer a backwards compatible lookup
	TMap<FString, FRigModuleReference*> ModuleByPath;
	
	for (FRigModuleReference& Module : Modules)
	{
		Module.CachedChildren.Reset();

		if(Module.ParentPath_DEPRECATED.IsEmpty())
		{
			ModuleByName.Add(Module.GetFName(), &Module);
		}
		else
		{
			ModuleByPath.Add(Module.GetModulePath(), &Module);
		}
	}
	
	RootModules.Reset();
	for (FRigModuleReference& Module : Modules)
	{
		if (!Module.HasParentModule())
		{
			RootModules.Add(&Module);
		}
		else
		{
			if (FRigModuleReference** ParentModule = ModuleByName.Find(Module.ParentModuleName))
			{
				(*ParentModule)->CachedChildren.Add(&Module);
			}
			else if (FRigModuleReference** ParentModuleByPath = ModuleByPath.Find(Module.ParentPath_DEPRECATED))
			{
				(*ParentModuleByPath)->CachedChildren.Add(&Module);
			}
		}
	}
}

FRigModuleReference* FModularRigModel::FindModule(const FName& InModuleName)
{
	if(InModuleName.IsNone())
	{
		return nullptr;
	}
	
	FRigModuleReference* FoundModule = Modules.FindByPredicate([InModuleName](const FRigModuleReference& Module)
	{
		return Module.Name == InModuleName;
	});

	if(FoundModule == nullptr)
	{
		FoundModule = const_cast<FRigModuleReference*>(FindModuleByPath(InModuleName.ToString()));
#if WITH_EDITOR
		if(FoundModule && !IsLoading())
		{
			const int32 NumReceivedOldModulePaths = ReceivedOldModulePaths.Num(); 
			if(ReceivedOldModulePaths.AddUnique(InModuleName) == NumReceivedOldModulePaths)
			{
				if(const UObject* Outer = GetOuter())
				{
					if(!IsRunningCookCommandlet() && !IsRunningCookOnTheFly())
					{
						UE_LOGF(
							LogControlRig,
							Warning,
							"%ls: Module '%ls' has been accessed using an old module path ('%ls'). Please consider updating your code.",
							*Outer->GetPathName(),
							*FoundModule->GetName(),
							*InModuleName.ToString()
						);
					}
				}
			}
		}
#endif
	}
	
	return FoundModule;
}

const FRigModuleReference* FModularRigModel::FindModule(const FName& InName) const
{
	FRigModuleReference* Module = const_cast<FModularRigModel*>(this)->FindModule(InName);
	return Module;
}

const FRigModuleReference* FModularRigModel::FindModuleByPath(const FString& InModulePath) const
{
	if(InModulePath.IsEmpty())
	{
		return nullptr;
	}
	
	return Modules.FindByPredicate([InModulePath](const FRigModuleReference& Module)
	{
		return Module.GetModulePath() == InModulePath;
	});
}

FRigModuleReference* FModularRigModel::GetParentModule(const FName& InName)
{
	if(const FRigModuleReference* Module = FindModule(InName))
	{
		return GetParentModule(Module);
	}
	return nullptr;
}

const FRigModuleReference* FModularRigModel::GetParentModule(const FName& InName) const
{
	FRigModuleReference* Module = const_cast<FModularRigModel*>(this)->GetParentModule(InName);
	return const_cast<FRigModuleReference*>(Module);
}

FRigModuleReference* FModularRigModel::GetParentModule(const FRigModuleReference* InChildModule)
{
	if(InChildModule)
	{
		if(!InChildModule->ParentModuleName.IsNone())
		{
			return FindModule(InChildModule->ParentModuleName);
		}
	}
	return nullptr;
}

const FRigModuleReference* FModularRigModel::GetParentModule(const FRigModuleReference* InChildModule) const
{
	FRigModuleReference* Module = const_cast<FModularRigModel*>(this)->GetParentModule(InChildModule);
	return const_cast<FRigModuleReference*>(Module);
}

bool FModularRigModel::IsModuleParentedTo(const FName& InChildModuleName, const FName& InParentModuleName) const
{
	const FRigModuleReference* ChildModule = FindModule(InChildModuleName);
	const FRigModuleReference* ParentModule = FindModule(InParentModuleName);
	if(ChildModule == nullptr || ParentModule == nullptr)
	{
		return false;
	}
	return IsModuleParentedTo(ChildModule, ParentModule);
}

bool FModularRigModel::IsModuleParentedTo(const FRigModuleReference* InChildModule, const FRigModuleReference* InParentModule) const
{
	if(InChildModule == nullptr || InParentModule == nullptr)
	{
		return false;
	}
	if(InChildModule == InParentModule)
	{
		return false;
	}
	TArray<const FRigModuleReference*> VisitedModules;
	while(InChildModule)
	{
		if (VisitedModules.Contains(InChildModule))
		{
			// we have found a cycle, lets prevent an infinite loop
			break;
		}
		VisitedModules.Add(InChildModule);
		
		if(InChildModule == InParentModule)
		{
			return true;
		}
		InChildModule = GetParentModule(InChildModule);
	}

	return false;
}

TArray<const FRigModuleReference*> FModularRigModel::FindModuleInstancesOfClass(const FString& InModuleClassPath) const
{
	TArray<const FRigModuleReference*> Result;
	FString ModuleClassPath = InModuleClassPath;
	ModuleClassPath.RemoveFromEnd(TEXT("_C"));
	ForEachModule([&Result, &ModuleClassPath](const FRigModuleReference* Module) -> bool
	{
		FString PackageName = Module->GetModuleAssetPath().GetAssetPathString();
		PackageName.RemoveFromEnd(TEXT("_C"));
		if (PackageName == ModuleClassPath)
		{
			Result.Add(Module);
		}
		return true;
	});
	return Result;
}

TArray<const FRigModuleReference*> FModularRigModel::FindModuleInstancesOfClass(const FAssetData& InModuleAsset) const
{
	return FindModuleInstancesOfClass(InModuleAsset.GetObjectPathString());
}

TArray<const FRigModuleReference*> FModularRigModel::FindModuleInstancesOfClass(TSoftClassPtr<UControlRig> InClass) const
{
	return FindModuleInstancesOfSource(FControlRigAssetSoftReference(InClass));
}

TArray<const FRigModuleReference*> FModularRigModel::FindModuleInstancesOfSource(const FControlRigAssetSoftReference& InModuleSource) const
{
	return FindModuleInstancesOfClass(InModuleSource.ToSoftObjectPath().GetAssetPathString());
}

TArray<FName> FModularRigModel::GetSupportedEvents() const
{
	TArray<FName> Result;
	ForEachModule([&Result](const FRigModuleReference* Module) -> bool
	{
		const FControlRigAssetStrongReference AssetReference = Module->GetModuleAsset();
		if (AssetReference.IsValid())
		{
			TArray<FName> Events = AssetReference.GetSupportedEvents();
			for (const FName& Event : Events)
			{
				Result.AddUnique(Event);
			}
		}
		return true;
	});
	return Result;
}

void FModularRigModel::ForEachModule(TFunction<bool(const FRigModuleReference*)> PerModule, bool bDepthFirst) const
{
	if (bDepthFirst)
	{
		for(const FRigModuleReference* RootModule : RootModules)
		{
			if (!TraverseModules(RootModule, PerModule))
			{
				break;
			}
		}
	}
	else
	{
		TArray<FRigModuleReference*> ModuleInstances = RootModules;
		for (int32 Index=0; Index < ModuleInstances.Num(); ++Index)
		{
			if (!PerModule(ModuleInstances[Index]))
			{
				break;
			}
			ModuleInstances.Append(ModuleInstances[Index]->CachedChildren);
		}
	}
}

bool FModularRigModel::TraverseModules(const FRigModuleReference* InModuleReference, TFunction<bool(const FRigModuleReference*)> PerModule)
{
	if (!PerModule(InModuleReference))
	{
		return false;
	}
	for (const FRigModuleReference* ChildModule : InModuleReference->CachedChildren)
	{
		if (!TraverseModules(ChildModule, PerModule))
		{
			return false;
		}
	}
	return true;
}

TArray<FName> FModularRigModel::SortModuleNames(const TArray<FName>& InModuleNames) const
{
	TArray<FName> SortedModuleNames;
	ForEachModule([&InModuleNames, &SortedModuleNames](const FRigModuleReference* Module) -> bool
	{
		if(InModuleNames.Contains(Module->GetFName()))
		{
			SortedModuleNames.AddUnique(Module->GetFName());
		}
		return true;
	});
	return SortedModuleNames;
}
