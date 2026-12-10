// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/UnrealMemory.h"
#include "Misc/AssertionMacros.h"
#include "Misc/ConfigCacheIni.h"
#include "Templates/UnrealTemplate.h"
#include "Tests/ScopedCDOProperty.h"
#include "UObject/Class.h"
#include "UObject/Object.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"

/**
 * Snapshots every config property of a settings object (a CDO or a per-object-config instance) and restores them when destroyed.
 *
 * Restore puts back each config property that changed and calls PreEditChange/PostEditChangeProperty for it. When a property or
 * one of the object's ini sections changed, it saves the object's config, which also rewrites values a setter saved to the ini
 * during the scope. Ini keys and sections that did not exist at construction are removed again, so no default values are left
 * pinned in the ini.
 *
 * SetTransient changes a config property in memory only, with no notification and no SaveConfig. Unless something saves the
 * object's config during the scope (a setter on the same object does), the ini keeps its value even when the run stops before
 * the restore (debugger stop, crash). Use it for settings whose setters save immediately.
 *
 * Example:
 *     FScopedConfigRestore RestoreSettings(Sequencer->GetSequencerSettings());
 *     RestoreSettings.SetTransient(TEXT("KeyInterpolation"), EMovieSceneKeyInterpolation::Linear);
 */
class FScopedConfigRestore : FNoncopyable
{
public:
	[[nodiscard]] explicit FScopedConfigRestore(UObject* InObject)
		: Object(InObject)
	{
		check(IsInGameThread());

		if (!ensureMsgf(InObject, TEXT("FScopedConfigRestore: null settings object")))
		{
			return;
		}

		const UClass* Class = InObject->GetClass();
		for (TFieldIterator<FProperty> It(Class); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_Config))
			{
				ConfigProperties.Add(*It);
			}
		}

		Snapshot = static_cast<uint8*>(FMemory::Malloc(Class->GetPropertiesSize(), Class->GetMinAlignment()));
		FMemory::Memzero(Snapshot, Class->GetPropertiesSize());

		// Initializes every snapshot value, then copies the object's values in.
		for (const FProperty* Property : ConfigProperties)
		{
			Property->InitializeValue_InContainer(Snapshot);
		}
		for (const FProperty* Property : ConfigProperties)
		{
			Property->CopyCompleteValue_InContainer(Snapshot, InObject);
		}

		for (const FProperty* Property : ConfigProperties)
		{
			FConfigSectionState Section = GetConfigSection(InObject, Property);
			const bool bListed = ConfigSections.ContainsByPredicate([&Section](const FConfigSectionState& InListed)
			{
				return InListed.Filename == Section.Filename && InListed.Section == Section.Section;
			});
			if (!bListed)
			{
				if (const FConfigSection* Contents = GConfig ? GConfig->GetSection(*Section.Section, false, Section.Filename) : nullptr)
				{
					Section.bExisted = true;
					Section.Contents = *Contents;
				}
				ConfigSections.Add(MoveTemp(Section));
			}
		}
	}

	FScopedConfigRestore(FScopedConfigRestore&&) = delete;
	FScopedConfigRestore& operator=(FScopedConfigRestore&&) = delete;

	~FScopedConfigRestore()
	{
		Restore();

		if (Snapshot)
		{
			for (const FProperty* Property : ConfigProperties)
			{
				Property->DestroyValue_InContainer(Snapshot);
			}
			FMemory::Free(Snapshot);
		}
	}

	/**
	 * Sets a config property in memory only: no PostEditChangeProperty and no SaveConfig.
	 * PropertyType must match the UPROPERTY type; it is checked the same way TScopedCDOProperty checks it.
	 */
	template<typename PropertyType>
	void SetTransient(FName InPropertyName, const PropertyType& InValue)
	{
		check(IsInGameThread());

		UObject* const TargetObject = Object.Get();
		FProperty* const* Property = ConfigProperties.FindByPredicate([InPropertyName](const FProperty* InCandidate)
		{
			return InCandidate->GetFName() == InPropertyName;
		});
		if (ensureMsgf(TargetObject && Property, TEXT("FScopedConfigRestore: no config property '%s' to set"), *InPropertyName.ToString()))
		{
			UE::Automation::Private::ValidateCDOPropertyType<PropertyType>(*Property, InPropertyName);
			UE::Automation::Private::WriteCDOProperty<PropertyType>(*Property, TargetObject, InValue);
		}
	}

	/**
	 * Puts back every config property that changed since construction and saves the config if any property or ini section
	 * changed, then removes the object's ini keys and sections that did not exist at construction. Safe to call more than once.
	 */
	void Restore()
	{
		check(IsInGameThread());

		UObject* const TargetObject = Object.Get();
		if (!TargetObject || !Snapshot)
		{
			return;
		}

		bool bAnyRestored = false;
		for (FProperty* Property : ConfigProperties)
		{
			if (IsUnchanged(Property, TargetObject))
			{
				continue;
			}

			bAnyRestored = true;
#if WITH_EDITOR
			TargetObject->PreEditChange(Property);
#endif
			Property->CopyCompleteValue_InContainer(TargetObject, Snapshot);
#if WITH_EDITOR
			FPropertyChangedEvent ChangedEvent(Property, EPropertyChangeType::ValueSet);
			TargetObject->PostEditChangeProperty(ChangedEvent);
#endif
		}

		const bool bAnySectionChanged = ConfigSections.ContainsByPredicate([](const FConfigSectionState& InSection)
		{
			return !IsSectionUnchanged(InSection);
		});
		if (bAnyRestored || bAnySectionChanged)
		{
			TargetObject->SaveConfig(CPF_Config, nullptr, GConfig, /*bAllowCopyToDefaultObject*/ false);
		}

		if (GConfig)
		{
			for (const FConfigSectionState& Section : ConfigSections)
			{
				if (!Section.bExisted)
				{
					// Removes the section from every config layer, including the saved layer.
					if (GConfig->RemoveSectionFromBranch(*Section.Section, *Section.Filename))
					{
						GConfig->Flush(false, Section.Filename);
					}
					else if (GConfig->DoesSectionExist(*Section.Section, Section.Filename))
					{
						GConfig->EmptySection(*Section.Section, Section.Filename);
					}
					continue;
				}

				const FConfigSection* Current = GConfig->GetSection(*Section.Section, false, Section.Filename);
				TArray<FName> Keys;
				if (Current)
				{
					Current->GetKeys(Keys);
				}
				bool bRemovedKey = false;
				for (const FName Key : Keys)
				{
					if (!Section.Contents.Contains(Key))
					{
						bRemovedKey |= GConfig->RemoveKeyFromSection(*Section.Section, Key, Section.Filename);
					}
				}
				if (bRemovedKey)
				{
					GConfig->Flush(false, Section.Filename);
				}
			}
		}
	}

private:
	/** An ini section the object's config properties save to, whether it existed at construction, and its contents then. */
	struct FConfigSectionState
	{
		FString Filename;
		FString Section;
		bool bExisted = false;
		FConfigSection Contents;
	};

	/** True when the section's current contents in GConfig match its contents at construction. */
	static bool IsSectionUnchanged(const FConfigSectionState& InSection)
	{
		const FConfigSection* Current = GConfig ? GConfig->GetSection(*InSection.Section, false, InSection.Filename) : nullptr;
		if (!Current || !InSection.bExisted)
		{
			return !Current && !InSection.bExisted;
		}
		if (Current->Num() != InSection.Contents.Num())
		{
			return false;
		}
		for (const TPair<FName, FConfigValue>& Pair : *Current)
		{
			if (!InSection.Contents.FindPair(Pair.Key, Pair.Value))
			{
				return false;
			}
		}
		return true;
	}

	/** Returns the ini file and section UObject::SaveConfig writes the property to. */
	static FConfigSectionState GetConfigSection(UObject* InObject, const FProperty* InProperty)
	{
		FConfigSectionState Result;
		const bool bGlobalConfig = InProperty->HasAnyPropertyFlags(CPF_GlobalConfig);
		Result.Filename = bGlobalConfig ? InProperty->GetOwnerClass()->GetConfigName() : GetConfigFilename(InObject);
		if (UsesPerObjectConfig(InObject))
		{
			const UObject* Outermost = InObject->GetOutermost();
			const FString PathName = Outermost == GetTransientPackage() ? InObject->GetName() : InObject->GetPathName(Outermost);
			Result.Section = PathName + TEXT(" ") + InObject->GetClass()->GetName();
			InObject->OverridePerObjectConfigSection(Result.Section);
		}
		else
		{
			Result.Section = (bGlobalConfig ? InProperty->GetOwnerClass() : InObject->GetClass())->GetPathName();
			InObject->OverrideConfigSection(Result.Section);
		}
		return Result;
	}

	bool IsUnchanged(const FProperty* InProperty, const UObject* InObject) const
	{
		for (int32 Index = 0; Index < InProperty->ArrayDim; ++Index)
		{
			if (!InProperty->Identical_InContainer(InObject, Snapshot, Index))
			{
				return false;
			}
		}
		return true;
	}

	TWeakObjectPtr<UObject> Object;
	TArray<FProperty*> ConfigProperties;
	TArray<FConfigSectionState> ConfigSections;
	uint8* Snapshot = nullptr;
};
