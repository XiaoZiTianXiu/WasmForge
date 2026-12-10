// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PropertyAccessCheck.h"

#include "EditConditionEvaluator.h"
#include "PropertyPermissionList.h"
#include "UObject/Object.h"
#include "UObject/UnrealType.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "ClassViewerFilter.h"
#include "ClassViewerModule.h"
// UE 5.9 compat: UE6's IEditorAssetProvider set (55615820) is not ported; use UnrealEd's filter directly,
// exactly as UE6's UnrealEdEditorProviders.cpp implements PassesAssetReferenceFilter.
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "UObject/SoftObjectPath.h"

// Compatibility switch, not a security boundary - script can set it. Registered here so every
// editor-scripting entry point can share one opt-in; the gate functions below never read it.
static TAutoConsoleVariable<bool> CVarEnforceEditorPropertyAccess(
	TEXT("Editor.Scripting.EnforceEditorPropertyAccess"),
	false,
	TEXT("When true, editor scripting property access (the Python 'unreal' bindings, and future "
		"Blueprint / UKismetSystemLibrary editor-property access) also enforces the property editor's "
		"edit gates rather than only the property flags. Default false preserves the historical "
		"flags-only behavior. Entry points opt in individually, so this does not cover callers that "
		"always enforce (the AI toolset registry) or that never consult it."),
	ECVF_Default);
#endif // WITH_EDITOR

namespace UE::PropertyEditor
{
	namespace
	{
		/** Names the reason behind a denying property-flags result. */
		EPropertyAccessDenial DecodeFlagsDenial(EPropertyAccessResultFlags Access)
		{
			if (EnumHasAnyFlags(Access, EPropertyAccessResultFlags::ReadOnly))
			{
				return EPropertyAccessDenial::ReadOnly;
			}
			if (EnumHasAnyFlags(Access, EPropertyAccessResultFlags::CannotEditTemplate))
			{
				return EPropertyAccessDenial::CannotEditTemplate;
			}
			if (EnumHasAnyFlags(Access, EPropertyAccessResultFlags::CannotEditInstance))
			{
				return EPropertyAccessDenial::CannotEditInstance;
			}
			if (EnumHasAnyFlags(Access, EPropertyAccessResultFlags::AccessProtected))
			{
				return EPropertyAccessDenial::AccessProtected;
			}
			return EPropertyAccessDenial::UndecodedFlags;
		}
	}

	FPropertyAccessResult CheckCanSetProperty(const FCanSetPropertyContext& Context)
	{
		FPropertyAccessResult Result;
		const FProperty* Property = Context.Property;
		if (!Property)
		{
			return Result;
		}

		const bool bOwnerIsTemplate = Context.OwnerIsTemplateOverride.IsSet()
			? Context.OwnerIsTemplateOverride.GetValue()
			: (Context.OwnerObject && PropertyAccessUtil::IsObjectTemplate(Context.OwnerObject));

		if (!Context.bIgnorePropertyFlags)
		{
			const EPropertyAccessResultFlags Access =
				PropertyAccessUtil::CanSetPropertyValue(Property, Context.ReadOnlyFlags, bOwnerIsTemplate);
			Result.AccessFlags = Access;
			if (EnumHasAnyFlags(Access, EPropertyAccessResultFlags::PermissionDenied))
			{
				Result.Denial = DecodeFlagsDenial(Access);
				return Result;
			}
		}

#if WITH_EDITOR
		if (Context.OwnerObject && !Context.OwnerObject->CanEditChange(Property))
		{
			Result.Denial = EPropertyAccessDenial::CannotEditChange;
			return Result;
		}

		if (Context.OwnerStruct && Context.ContainerMemory)
		{
			PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
			const bool bEditable = EditConditionEvaluator::IsPropertyEditable(
				Property, Context.OwnerStruct, Context.ContainerMemory);
			PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS
			if (!bEditable)
			{
				Result.Denial = EPropertyAccessDenial::DisabledByEditCondition;
				Result.Detail = Property->GetMetaData(TEXT("EditCondition"));
				return Result;
			}
		}

		if (Context.OwnerStruct
			&& !FPropertyEditorPermissionList::Get().DoesPropertyPassFilter(Context.OwnerStruct, Property->GetFName()))
		{
			Result.Denial = EPropertyAccessDenial::PermissionListFiltered;
			return Result;
		}
#endif // WITH_EDITOR

		return Result;
	}

	FPropertyAccessResult CheckCanSetProperty(const UObject* OwnerObject, const FProperty* Property, uint64 ReadOnlyFlags)
	{
		FCanSetPropertyContext Context;
		Context.Property = Property;
		Context.OwnerObject = OwnerObject;
		Context.OwnerStruct = OwnerObject ? OwnerObject->GetClass() : nullptr;
		Context.ContainerMemory = OwnerObject;
		Context.ReadOnlyFlags = ReadOnlyFlags;
		return CheckCanSetProperty(Context);
	}

	FPropertyAccessResult CheckCanGetProperty(const UStruct* OwnerStruct, const FProperty* Property, const bool bIgnorePropertyFlags)
	{
		FPropertyAccessResult Result;
		if (!Property)
		{
			return Result;
		}

		if (!bIgnorePropertyFlags)
		{
			const EPropertyAccessResultFlags Access = PropertyAccessUtil::CanGetPropertyValue(Property);
			Result.AccessFlags = Access;
			if (EnumHasAnyFlags(Access, EPropertyAccessResultFlags::PermissionDenied))
			{
				Result.Denial = DecodeFlagsDenial(Access);
				return Result;
			}
		}

#if WITH_EDITOR
		if (OwnerStruct
			&& !FPropertyEditorPermissionList::Get().DoesPropertyPassFilter(OwnerStruct, Property->GetFName()))
		{
			Result.Denial = EPropertyAccessDenial::PermissionListFiltered;
			return Result;
		}
#endif // WITH_EDITOR

		return Result;
	}

	FPropertyAccessResult CheckCanGetProperty(const UObject* OwnerObject, const FProperty* Property)
	{
		return CheckCanGetProperty(OwnerObject ? OwnerObject->GetClass() : nullptr, Property);
	}

	bool IsClassAllowed(const UClass* Class)
	{
		if (!IsValid(Class))
		{
			return false;
		}

#if WITH_EDITOR
		FClassViewerModule* ClassViewerModule = FModuleManager::GetModulePtr<FClassViewerModule>("ClassViewer");
		if (!ClassViewerModule)
		{
			return true;
		}

		// The global filter is registered by hosts that restrict which classes are available. When
		// nothing is registered (a normal editor) there is no filtering and every class is allowed.
		const TSharedPtr<IClassViewerFilter>& GlobalFilter = ClassViewerModule->GetGlobalClassViewerFilter();
		if (!GlobalFilter.IsValid())
		{
			return true;
		}

		return GlobalFilter->IsClassAllowed(
			FClassViewerInitializationOptions(), Class, ClassViewerModule->CreateFilterFuncs());
#else
		return true;
#endif
	}

#if WITH_EDITOR
	namespace
	{
		// Finds the asset data for a reference by path, without loading it: the object if it is already in memory,
		// otherwise the asset registry's entry, otherwise the registry's only asset in the package.
		bool FindReferencedAssetData(const FSoftObjectPath& Path, FAssetData& OutAssetData)
		{
			if (const UObject* Resolved = Path.ResolveObject())
			{
				OutAssetData = FAssetData(Resolved);
				return OutAssetData.IsValid();
			}

			IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
			OutAssetData = AssetRegistry.GetAssetByObjectPath(Path);
			if (!OutAssetData.IsValid())
			{
				// Package-name fallback, trusted only when unambiguous (exactly one candidate) -
				// GetAssetsByPackageName's order isn't guaranteed otherwise.
				TArray<FAssetData> Candidates;
				AssetRegistry.GetAssetsByPackageName(FName(*FPackageName::ObjectPathToPackageName(Path.ToString())), Candidates);
				if (Candidates.Num() == 1)
				{
					OutAssetData = Candidates[0];
				}
			}
			return OutAssetData.IsValid();
		}

		// Whether the project's asset reference policy lets Referencer's asset reference Target. Permissive when
		// there is no referencer, no policy, or Target is not valid, as there is then nothing to ask.
		bool PassesAssetReferencePolicy(const UObject* Referencer, const FAssetData& Target)
		{
			if (!Referencer || !Target.IsValid())
			{
				return true;
			}

			if (!GEditor)
			{
				return true;
			}
			FAssetReferenceFilterContext Context;
			Context.AddReferencingAsset(FAssetData(Referencer));
			const TSharedPtr<IAssetReferenceFilter> Filter = GEditor->MakeAssetReferenceFilter(Context);
			return !Filter.IsValid() || Filter->PassesFilter(Target, nullptr);
		}
	}
#endif // WITH_EDITOR

	bool CanReferenceAsset(const UObject* Referencer, const FSoftObjectPath& Target)
	{
#if WITH_EDITOR
		FAssetData TargetAssetData;
		return Target.IsNull() || !FindReferencedAssetData(Target, TargetAssetData) || PassesAssetReferencePolicy(Referencer, TargetAssetData);
#else
		return true;
#endif
	}

	bool ShouldEnforceEditorPropertyAccess()
	{
#if WITH_EDITOR
		return CVarEnforceEditorPropertyAccess.GetValueOnAnyThread();
#else
		return false;
#endif
	}
}
