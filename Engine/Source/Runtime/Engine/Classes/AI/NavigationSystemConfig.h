// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AI/Navigation/NavigationTypes.h"
#include "AI/Navigation/NavAgentSelector.h"
#include "NavigationSystemConfig.generated.h"

class UNavigationSystemBase;
class UWorld;


/** Per-world override for a navigation generation flag. UseProjectSetting keeps the project/CDO default;
 *  ForceEnabled / ForceDisabled set the flag for this world only. */
UENUM()
enum class ENavConfigOverride : uint8
{
	UseProjectSetting,
	ForceEnabled,
	ForceDisabled,
};

UCLASS(config = Engine, defaultconfig, EditInlineNew, DisplayName = "Generic Navigation System Config", collapseCategories, MinimalAPI)
class UNavigationSystemConfig : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category=Navigation, meta = (MetaClass = "/Script/Engine.NavigationSystemBase", NoResetToDefault))
	FSoftClassPath NavigationSystemClass;

	/** NavigationSystem's properties in Project Settings define all possible supported agents,
	 *	but a specific navigation system can choose to support only a subset of agents.*/
	UPROPERTY(EditAnywhere, Category = Navigation)
	FNavAgentSelector SupportedAgentsMask;

	/** If not None indicates which of navigation datas and supported agents are 
	 * going to be used as the default ones. If navigation agent of this type does 
	 * not exist or is not enabled then the first available nav data will be used 
	 * as the default one */
	UPROPERTY(EditAnywhere, Category = Navigation)
	FName DefaultAgentName;

	/** Per-world override for UNavigationSystemV1::bGenerateNavigationOnlyAroundNavigationInvokers, letting a single
	 *  map opt into invoker-only generation without changing the project-wide setting. */
	UPROPERTY(EditAnywhere, Category = Navigation)
	ENavConfigOverride InvokerGenerationModeOverride = ENavConfigOverride::UseProjectSetting;

	/** Per-world override for UNavigationSystemV1::bPreserveTilesOutsideInvokerRadius (hybrid invoker mode). */
	UPROPERTY(EditAnywhere, Category = Navigation)
	ENavConfigOverride PreserveTilesOutsideInvokerRadiusOverride = ENavConfigOverride::UseProjectSetting;

	/** Per-world override for ARecastNavMesh::bEnableProgressiveBuild on this world's navmesh data (background coverage). */
	UPROPERTY(EditAnywhere, Category = Navigation)
	ENavConfigOverride ProgressiveBuildOverride = ENavConfigOverride::UseProjectSetting;

protected:
	/** If true it means the navigation system settings are overridden from another source (like a NavConfigOverrideActor) */
	UPROPERTY(VisibleAnywhere, Category = Navigation)
	uint32 bIsOverriden : 1; 
	
public:
	ENGINE_API UNavigationSystemConfig(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	ENGINE_API virtual UNavigationSystemBase* CreateAndConfigureNavigationSystem(UWorld& World) const;

#if WITH_EDITOR
	ENGINE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif // WITH_EDITOR

	void SetIsOverriden(const bool bInNewValue) { bIsOverriden = bInNewValue; }

	static ENGINE_API TSubclassOf<UNavigationSystemConfig> GetDefaultConfigClass();
};

UCLASS(MinimalAPI, HideCategories=Navigation)
class UNullNavSysConfig : public UNavigationSystemConfig
{
	GENERATED_BODY()
public:
	UNullNavSysConfig(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};
