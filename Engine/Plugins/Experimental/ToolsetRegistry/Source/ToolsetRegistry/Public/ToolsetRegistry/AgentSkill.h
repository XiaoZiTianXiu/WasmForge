// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "AgentSkill.generated.h"

#define UE_API TOOLSETREGISTRY_API

class UBlueprintFunctionLibrary;
class FPathPermissionList;

/// Detailed information about a specific AgentSkill.
USTRUCT(BlueprintType)
struct FAgentSkillDetails
{
	GENERATED_USTRUCT_BODY()

public:
	/// Detailed information about how to use the skill.
	UPROPERTY(BlueprintReadWrite, Category = "AgentSkill")
	FString Instructions;
};

UCLASS(Blueprintable, MinimalAPI)
class UAgentSkill : public UObject
{
	GENERATED_BODY()

public:
	/// A brief description of what the skill does or how it should be used.
	UPROPERTY(EditDefaultsOnly, Category="AgentSkill", meta=(MultiLine=true))
	FString Description;

	/// Returns detailed information about how to use this skill.
	UE_API FAgentSkillDetails GetDetails() const;

protected:
	/// Generates the final prompt text for the Agent Skill.
	UFUNCTION(BlueprintNativeEvent, Category="AgentSkill")
	FString GeneratePrompt(const FString& InitialInstructions) const;
	virtual FString GeneratePrompt_Implementation(const FString& InitialInstructions) const
	{
		return InitialInstructions;
	}

	/// Detailed instructions for how to use this skill and its associated tools.
	UPROPERTY(EditDefaultsOnly, Category = "AgentSkill", meta = (MultiLine = true))
	FString Instructions;

	friend class FAgentSkillSpec;
	friend class UAgentSkillToolset;
};

/// Provides tools for listing, reading, and creating/updating skills.
UCLASS(BlueprintType, Hidden, MinimalAPI)
class UAgentSkillToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Gets a summary of all AgentSkills in the project.
	 * @return A dictionary where the key is the Skill path and the value is a description.
	 */
	UFUNCTION(meta = (AIRuntimeCallable, AIAccessMode = "Read"), Category="Agent Skill")
	static UE_API TMap<FString, FString> ListSkills();

	/**
	 * Returns detailed information about a specific set of AgentSkills.
	 * @param SkillPaths A list of paths to the AgentSkills to retrieve.
	 * @return A dictionary where the key is the Skill path and the value is detailed info.
	 */
	UFUNCTION(meta = (AIRuntimeCallable, AIAccessMode = "Read"), Category = "Agent Skill")
	static UE_API TMap<FString, FAgentSkillDetails> GetSkills(const TArray<FString>& SkillPaths);

	/**
	 * Creates a new AgentSkill.
	 * This should ONLY be called after getting explicit direction or permission from the user.
	 * @param FolderPath The folder in which to create the skill. i.e. /Game/Skills/.
	 * @param AssetName The name of the skill to create i.e. MySkill.
	 * @param Description The brief description of the skill.
	 * @param Details Detailed information about how to use the skill.
	 * @return The path for the created Skill class. Empty if unsuccessful.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "Agent Skill")
	static UE_API FString CreateSkill(
		const FString& FolderPath, const FString& AssetName, const FString& Description, const FAgentSkillDetails& Details);

	/**
	 * Updates an existing AgentSkill.
	 * This should ONLY be called after getting explicit direction or permission from the user.
	 * @param SkillPath The full path to the skill to modify i.e. /Game/Skills/MySkill.MySkill_C.
	 * @param Description The brief description of the skill.
	 * @param Details Detailed information about how to use the skill.
	 * @return True if the skill was updated.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "Agent Skill")
	static UE_API bool UpdateSkill(
		const FString& SkillPath, const FString& Description, const FAgentSkillDetails& Details);


	/** Returns the additional path permissions applied to ListSkills and GetSkills. */
	static UE_API const FPathPermissionList& GetSkillPathPermissionList();

	/**
	 * Mutable access to the additional path permissions applied to ListSkills and GetSkills.
	 * Entries are full skill class paths or package path prefixes. Modify on the game thread.
	 * Use an explicit owner and unregister it when the owning system shuts down.
	 */
	static UE_API FPathPermissionList& SetSkillPathPermissionList();

private:
	static FPathPermissionList SkillPathPermissions;
};

#undef UE_API
