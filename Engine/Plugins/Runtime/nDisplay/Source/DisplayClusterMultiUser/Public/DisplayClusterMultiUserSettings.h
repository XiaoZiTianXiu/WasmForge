// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPtr.h"

#include "DisplayClusterMultiUserSettings.generated.h"

#define UE_API DISPLAYCLUSTERMULTIUSER_API

class UPackage;

/** Decision of the nDisplay Multi-User transaction filter for one object. */
enum class EDisplayClusterMultiUserFilterResult : uint8
{
	/** Replicate the object. */
	Include,
	/** Don't replicate the object. */
	Exclude,
	/** Leave the decision to the other Multi-User filters (Concert's defaults). */
	UseDefault
};

/**
 * Which objects nDisplay adds to or removes from Multi-User (Concert) transactions, and so which edits reach the
 * cluster's render nodes. Stored in the project's DefaultEngine.ini, which render nodes read when they start. A script edit
 * (edit_property, set_editor_property) always applies to the session; it is saved only when that file is writable (a
 * failed save is logged as an error naming the file).
 *
 * By default nDisplay replicates non-template nDisplay config objects (stages placed in a level, not assets), data layer
 * instances and classes with the DisplayClusterMultiUserInclude metadata; Concert's own filters decide the rest.
 * ExcludedClasses wins over nDisplay's include rules. Each list also matches subclasses. These rules are one Multi-User
 * transaction filter among those other plugins may register, and Concert takes the answer of the first filter that
 * includes or excludes an object: an object another filter includes may still be replicated, and an object nDisplay
 * includes skips Concert's own class filters (UConcertSyncConfig ExcludeTransactionClassFilters).
 *
 * Render nodes join Multi-User when they are launched: nDisplay Launch with connect_to_multi_user set
 * (unreal.DisplayClusterLaunchEditorProjectSettings), or Switchboard. A running node can't join or leave a session.
 */
UCLASS(MinimalAPI, config = Engine, defaultconfig, BlueprintType, meta = (DisplayName = "nDisplay Multi-User"))
class UDisplayClusterMultiUserSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UE_API UDisplayClusterMultiUserSettings();

	/**
	 * The filter decision for Object, using this object's lists. Package is the package the transaction records the
	 * object in. Objects of excluded classes are excluded; the default nDisplay rules and AdditionalIncludedClasses
	 * include persistent non-template objects (not transient, not in the transient package).
	 */
	UE_API EDisplayClusterMultiUserFilterResult GetFilterResult(const UObject* Object, const UPackage* Package) const;

#if WITH_EDITOR
	//~ Begin UObject interface
	UE_API virtual void PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent) override;
	//~ End UObject interface
#endif

public:
	/** Classes whose persistent, non-template objects are also replicated, e.g. actor classes that are not under a level. */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Transactions")
	TArray<TSoftClassPtr<UObject>> AdditionalIncludedClasses;

	/** Classes whose objects are never replicated by Multi-User, including the default nDisplay types. */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Transactions")
	TArray<TSoftClassPtr<UObject>> ExcludedClasses;
};

#undef UE_API
