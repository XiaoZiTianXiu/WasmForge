// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "MaterialInstanceToolset.generated.h"

class UMaterialInstanceConstant;
class UMaterialInterface;
class UTexture;
class FJsonValue;

/** The type of a material parameter. */
UENUM(BlueprintType)
enum class EMaterialInstanceParameterType : uint8
{
	Scalar,
	Vector,
	Texture,
	StaticSwitch,
};

/**
 * Describes a single parameter exposed by a material or material instance.
 */
USTRUCT(BlueprintType)
struct FMaterialParameter
{
	GENERATED_BODY()

	/** The parameter name as defined in the material graph. */
	UPROPERTY(BlueprintReadWrite, Category = "MaterialInstanceToolset")
	FString Name;

	/** The parameter type. */
	UPROPERTY(BlueprintReadWrite, Category = "MaterialInstanceToolset")
	EMaterialInstanceParameterType Type = EMaterialInstanceParameterType::Scalar;
};

/**
 * Creates and modifies MaterialInstanceConstant assets.
 */
UCLASS(BlueprintType, MinimalAPI)
class UMaterialInstanceToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Creates a new MaterialInstanceConstant asset derived from a parent material.
	 *
	 * Material instances expose the parent's parameters without triggering a full shader
	 * recompile when parameter values change.
	 * @param FolderPath The content-browser path to the folder for the new asset.
	 * @param AssetName The name of the new asset.
	 * @param Parent The parent Material or MaterialInstance to derive from.
	 * @return The newly created MaterialInstanceConstant.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialInstanceToolset")
	static UMaterialInstanceConstant* Create(const FString& FolderPath, const FString& AssetName, UMaterialInterface* Parent);

	/**
	 * Returns all parameters exposed by a material or instance, with their names and types.
	 * @param Material The Material or MaterialInstance to query.
	 * @return A list of MaterialParameter entries, each with a name and a type.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialInstanceToolset")
	static TArray<FMaterialParameter> ListParameters(UMaterialInterface* Material);

	/**
	 * Gets the current value of a scalar parameter on a material instance.
	 * @param Instance The MaterialInstanceConstant to query.
	 * @param Name The parameter name.
	 * @return The effective scalar (float) value, inheriting from the parent if not overridden.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialInstanceToolset")
	static float GetScalarParameter(UMaterialInstanceConstant* Instance, const FString& Name);

	/**
	 * Sets the value of a scalar parameter on a material instance.
	 * @param Instance The MaterialInstanceConstant to modify.
	 * @param Name The parameter name.
	 * @param Value The new scalar (float) value.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialInstanceToolset")
	static void SetScalarParameter(UMaterialInstanceConstant* Instance, const FString& Name, float Value);

	/**
	 * Gets the current value of a vector parameter on a material instance.
	 * @param Instance The MaterialInstanceConstant to query.
	 * @param Name The parameter name.
	 * @return The effective value as a LinearColor (RGBA), inheriting from the parent if not
	 *         overridden.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialInstanceToolset")
	static FLinearColor GetVectorParameter(UMaterialInstanceConstant* Instance, const FString& Name);

	/**
	 * Sets the value of a vector parameter on a material instance.
	 * @param Instance The MaterialInstanceConstant to modify.
	 * @param Name The parameter name.
	 * @param Value The new value as a LinearColor (RGBA). Use values in the range 0-1 for
	 *        standard colors; values above 1 are valid for HDR and emissive.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialInstanceToolset")
	static void SetVectorParameter(UMaterialInstanceConstant* Instance, const FString& Name, FLinearColor Value);

	/**
	 * Gets the texture assigned to a texture parameter on a material instance.
	 * @param Instance The MaterialInstanceConstant to query.
	 * @param Name The parameter name.
	 * @return The assigned Texture, or null if the parameter is not overridden on this instance.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialInstanceToolset")
	static UTexture* GetTextureParameter(UMaterialInstanceConstant* Instance, const FString& Name);

	/**
	 * Assigns a texture to a texture parameter on a material instance.
	 * @param Instance The MaterialInstanceConstant to modify.
	 * @param Name The parameter name.
	 * @param Value The Texture asset to assign.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialInstanceToolset")
	static void SetTextureParameter(UMaterialInstanceConstant* Instance, const FString& Name, UTexture* Value);

	/**
	 * Gets the value of a static switch parameter on a material instance.
	 *
	 * Note: Overriding static switch parameters triggers a shader recompile.
	 * @param Instance The MaterialInstanceConstant to query.
	 * @param Name The parameter name.
	 * @return The effective boolean value, inheriting from the parent if not overridden.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialInstanceToolset")
	static bool GetStaticSwitchParameter(UMaterialInstanceConstant* Instance, const FString& Name);

	/**
	 * Sets the value of a static switch parameter on a material instance.
	 * @param Instance The MaterialInstanceConstant to modify.
	 * @param Name The parameter name.
	 * @param Value The new boolean value.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialInstanceToolset")
	static void SetStaticSwitchParameter(UMaterialInstanceConstant* Instance, const FString& Name, bool Value);

	/**
	 * Changes the parent of a material instance.
	 * @param Instance The MaterialInstanceConstant to modify.
	 * @param Parent The new parent Material or MaterialInstance.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialInstanceToolset")
	static void SetParent(UMaterialInstanceConstant* Instance, UMaterialInterface* Parent);

	/**
	 * Clears all parameter overrides on a material instance, reverting to parent defaults.
	 * @param Instance The MaterialInstanceConstant to clear.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialInstanceToolset")
	static void ClearParameters(UMaterialInstanceConstant* Instance);

	/**
	 * Enables or disables a parameter override on a material instance.
	 *
	 * Enabling sets the override to the current effective value. Disabling reverts to the
	 * parent. For non-static parameter types, disabling also discards the prior override value;
	 * re-enabling later restores the parent value, not the prior override. Static switches and
	 * static component masks preserve their value across toggle.
	 * @param Instance The MaterialInstanceConstant to modify.
	 * @param Name The parameter name.
	 * @param bOverride True to enable the override, False to clear it.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialInstanceToolset")
	static void SetParameterOverride(UMaterialInstanceConstant* Instance, const FString& Name, bool bOverride);

	/**
	 * Returns a human-readable text diff between two MaterialInstanceConstant assets.
	 * @param OldAssetPath Content path to the old MaterialInstanceConstant.
	 * @param NewAssetPath Content path to the new MaterialInstanceConstant.
	 * @return Diff text. Empty when the instances are identical.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialInstanceToolset")
	static FString Diff(const FString& OldAssetPath, const FString& NewAssetPath);

private:
	/** Returns the parameter names of Type known to Material. */
	static TArray<FName> GetParameterNames(UMaterialInterface* Material, EMaterialInstanceParameterType Type);

	/** "Scalar"/"Vector"/"Texture"/"StaticSwitch", for error messages and diff parameter keys. */
	static FString ParameterTypeLabel(EMaterialInstanceParameterType Type);

	/**
	 * Returns true if Instance is non-null and Name is a parameter of ExpectedType on it.
	 * Raises and returns false otherwise.
	 */
	static bool RequireParameter(UMaterialInstanceConstant* Instance, const FString& Name, EMaterialInstanceParameterType ExpectedType);

	/** Refreshes Instance's open editor, if any, to reflect a script-driven edit. */
	static void RefreshEditor(UMaterialInstanceConstant* Instance);

	static TSharedPtr<FJsonValue> Canonicalize(UMaterialInstanceConstant* Instance);

	friend class FMaterialInstanceToolsetSpec;
};
