// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterMultiUserSettings.h"

#include "DisplayClusterMultiUserLog.h"

#include "DisplayClusterConfigurationTypes_Base.h"
#include "UObject/Package.h"
#include "WorldPartition/DataLayer/DataLayerInstance.h"

namespace UE::DisplayClusterMultiUser::Private
{
	/** Whether Object is an instance of a loaded class in Classes (subclasses match). Unloaded classes have no objects. */
	bool IsInstanceOfAny(const UObject& Object, const TArray<TSoftClassPtr<UObject>>& Classes)
	{
		for (const TSoftClassPtr<UObject>& SoftClass : Classes)
		{
			const UClass* Class = SoftClass.Get();
			if (Class != nullptr && Object.IsA(Class))
			{
				return true;
			}
		}

		return false;
	}
}

UDisplayClusterMultiUserSettings::UDisplayClusterMultiUserSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("nDisplayMultiUser");
}

EDisplayClusterMultiUserFilterResult UDisplayClusterMultiUserSettings::GetFilterResult(const UObject* Object, const UPackage* Package) const
{
	using namespace UE::DisplayClusterMultiUser::Private;

	if (Object == nullptr)
	{
		return EDisplayClusterMultiUserFilterResult::UseDefault;
	}

	if (IsInstanceOfAny(*Object, ExcludedClasses))
	{
		return EDisplayClusterMultiUserFilterResult::Exclude;
	}

	const bool bIsPersistent = !Object->IsTemplate() && !Object->HasAnyFlags(RF_Transient) && Package != GetTransientPackage();
	const bool bIsDefaultType = Object->IsA<UDisplayClusterConfigurationData_Base>() || Object->IsA<UDataLayerInstance>();
	if ((bIsDefaultType && bIsPersistent)
		|| Object->GetClass()->HasMetaData(TEXT("DisplayClusterMultiUserInclude"))
		|| (bIsPersistent && IsInstanceOfAny(*Object, AdditionalIncludedClasses)))
	{
		return EDisplayClusterMultiUserFilterResult::Include;
	}

	return EDisplayClusterMultiUserFilterResult::UseDefault;
}

#if WITH_EDITOR
void UDisplayClusterMultiUserSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Persist script edits (edit_property) like the Project Settings panel does
	if (HasAnyFlags(RF_ClassDefaultObject) && !TryUpdateDefaultConfigFile(FString(), false))
	{
		UE_LOGF(LogDisplayClusterMultiUser, Error, "Couldn't save the nDisplay Multi-User settings to %ls (is it read-only?); the change applies to this session only", *GetDefaultConfigFilename());
	}
}
#endif
