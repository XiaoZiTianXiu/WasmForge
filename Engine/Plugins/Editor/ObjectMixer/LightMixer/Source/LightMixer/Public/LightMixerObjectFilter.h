// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/LightComponent.h"
#include "ObjectFilter/ObjectMixerEditorObjectFilter.h"

#include "Engine/Light.h"

#include "LightMixerObjectFilter.generated.h"

UCLASS(MinimalAPI, BlueprintType, EditInlineNew)
class ULightMixerObjectFilter : public UObjectMixerObjectFilter
{
	GENERATED_BODY()
public:
	
	virtual TSet<UClass*> GetObjectClassesToFilter() const override
	{
		return
		{
			ULightComponent::StaticClass()
		};
	}

	virtual TSet<TSubclassOf<AActor>> GetObjectClassesToPlace() const override
	{
		return
		{
			ALight::StaticClass()
		};
	}

	virtual bool GetShowTransientObjects() const override
	{
		return true;
	}

	virtual TSet<FName> GetColumnsToShowByDefault() const override
	{
		return 
		{
			"Intensity", "LightColor", "LightingChannels", "AttenuationRadius"
		};
	}

	virtual TSet<FName> GetForceAddedColumns() const override
	{
		return {"LightColor", "LightingChannels"};
	}

	virtual bool ShouldIncludeUnsupportedProperties() const override
	{
		return false;
	}

	virtual EObjectMixerInheritanceInclusionOptions GetObjectMixerPropertyInheritanceInclusionOptions() const override
	{
		return EObjectMixerInheritanceInclusionOptions::IncludeAllParentsAndChildren;
	}

	virtual EObjectMixerInheritanceInclusionOptions GetObjectMixerPlacementClassInclusionOptions() const override
	{
		return EObjectMixerInheritanceInclusionOptions::IncludeAllChildren;
	}
};
