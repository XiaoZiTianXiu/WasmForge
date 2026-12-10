// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Containers/UnrealString.h"
#include "ToolsetRegistry/AgentSkill.h"
#include "UObject/ObjectMacros.h"

#include "PCGToolsetSkills.generated.h"

/** Loads maintained PCG Markdown instructions when a skill is requested through the editor. */
UCLASS(Abstract)
class UPCGMarkdownSkill : public UAgentSkill
{
	GENERATED_BODY()

protected:
	virtual FString GeneratePrompt_Implementation(const FString& InitialInstructions) const override;

	FString SkillFile;
};

/** Entry point for PCG guidance; directs agents to the relevant specialist skills. */
UCLASS()
class UPCGSkill : public UPCGMarkdownSkill
{
	GENERATED_BODY()

public:
	UPCGSkill()
	{
		Description = TEXT("Guide PCG runtime setup, validation, performance and debugging, and handle requests to edit generated output. Other offline/editor-only authoring is not yet covered.");
		SkillFile = TEXT("SKILL.md");
	}
};

/** Inspect a level, identify the intended PCG targets and choose a runtime generation setup. */
UCLASS()
class UPCGRuntimeGenerationSetupSkill : public UPCGMarkdownSkill
{
	GENERATED_BODY()

public:
	UPCGRuntimeGenerationSetupSkill()
	{
		Description = TEXT("Inspect a level, identify the intended PCG targets and choose a runtime generation setup.");
		SkillFile = TEXT("runtime-generation-setup/SKILL.md");
	}
};

/** Build Landscape runtime grass with texture inputs, GPU points and primitive-table mesh spawning. */
UCLASS()
class UPCGLandscapeGrassSetupSkill : public UPCGMarkdownSkill
{
	GENERATED_BODY()

public:
	UPCGLandscapeGrassSetupSkill()
	{
		Description = TEXT("Build Landscape runtime grass with texture inputs, GPU points and primitive-table mesh spawning.");
		SkillFile = TEXT("runtime-generation-setup/landscape/SKILL.md");
	}
};

/** Build MeshTerrain runtime grass with GPU surface sampling, HLSL filtering and primitive-table mesh spawning. */
UCLASS()
class UPCGMeshTerrainGrassSetupSkill : public UPCGMarkdownSkill
{
	GENERATED_BODY()

public:
	UPCGMeshTerrainGrassSetupSkill()
	{
		Description = TEXT("Build MeshTerrain runtime grass with GPU surface sampling, HLSL filtering and primitive-table mesh spawning.");
		SkillFile = TEXT("runtime-generation-setup/meshterrain/SKILL.md");
	}
};

/** Validate existing runtime PCG setups, including manually authored graphs, and recommend configuration fixes. */
UCLASS()
class UPCGRuntimeGenerationValidationSkill : public UPCGMarkdownSkill
{
	GENERATED_BODY()

public:
	UPCGRuntimeGenerationValidationSkill()
	{
		Description = TEXT("Validate existing runtime PCG setups, including manually authored graphs, and recommend configuration fixes.");
		SkillFile = TEXT("runtime-generation-validation/SKILL.md");
	}
};

/** Validate Landscape grass grid alignment, vertical bounds, density and GPU configuration. */
UCLASS()
class UPCGLandscapeGrassValidationSkill : public UPCGMarkdownSkill
{
	GENERATED_BODY()

public:
	UPCGLandscapeGrassValidationSkill()
	{
		Description = TEXT("Validate Landscape grass grid alignment, vertical bounds, density and GPU configuration.");
		SkillFile = TEXT("runtime-generation-validation/landscape/SKILL.md");
	}
};

/** Validate MeshTerrain grass generation range, terrain sections and channels, GPU sampling, mesh selection and cell coverage. */
UCLASS()
class UPCGMeshTerrainGrassValidationSkill : public UPCGMarkdownSkill
{
	GENERATED_BODY()

public:
	UPCGMeshTerrainGrassValidationSkill()
	{
		Description = TEXT("Validate MeshTerrain grass generation range, terrain sections and channels, GPU sampling, mesh selection and cell coverage.");
		SkillFile = TEXT("runtime-generation-validation/meshterrain/SKILL.md");
	}
};

/** Configure runtime PCG for handheld and mobile memory, sampler and shader limits. */
UCLASS()
class UPCGRuntimeGenerationLowEndDevicesSkill : public UPCGMarkdownSkill
{
	GENERATED_BODY()

public:
	UPCGRuntimeGenerationLowEndDevicesSkill()
	{
		Description = TEXT("Configure runtime PCG for handheld and mobile memory, sampler and shader limits.");
		SkillFile = TEXT("runtime-generation/low-end-devices/SKILL.md");
	}
};

/** Profile PCG costs by grid, reduce repeated bounded work and minimize CPU/GPU transfers. */
UCLASS()
class UPCGPerformanceSkill : public UPCGMarkdownSkill
{
	GENERATED_BODY()

public:
	UPCGPerformanceSkill()
	{
		Description = TEXT("Profile PCG costs by grid, reduce repeated bounded work and minimize CPU/GPU transfers.");
		SkillFile = TEXT("performance/SKILL.md");
	}
};

/** Inspect PCG execution data and diagnose results through targeted queries or output-data logging. */
UCLASS()
class UPCGInspectDebugSkill : public UPCGMarkdownSkill
{
	GENERATED_BODY()

public:
	UPCGInspectDebugSkill()
	{
		Description = TEXT("Inspect PCG execution data and diagnose results through targeted queries or output-data logging.");
		SkillFile = TEXT("debug-inspection/SKILL.md");
	}
};

/** Recognize PCG-generated output, explain why direct edits to it are lost, and direct persistent changes to manual edits or graph changes. */
UCLASS()
class UPCGManualEditSkill : public UPCGMarkdownSkill
{
	GENERATED_BODY()

public:
	UPCGManualEditSkill()
	{
		Description = TEXT("Recognize PCG-generated actors and instances, explain why direct edits to them are lost on regeneration, and direct persistent changes to manual edits or graph changes.");
		SkillFile = TEXT("manual-edit/SKILL.md");
	}
};

UCLASS()
class UPCGGraphGenerationSkill : public UAgentSkill
{
	GENERATED_BODY()

protected:
	virtual FString GeneratePrompt_Implementation(const FString& InitialInstructions) const override;
};
