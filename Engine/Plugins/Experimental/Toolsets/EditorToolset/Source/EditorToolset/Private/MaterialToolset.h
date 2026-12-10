// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Materials/MaterialInterface.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "MaterialToolset.generated.h"

class UMaterial;
class UMaterialExpression;
class UMaterialFunction;
class UMaterialParameterCollection;
class FJsonValue;

/**
 * Describes the source feeding either an expression input pin or a material output property.
 *
 * InputName carries the pin name when the destination is an expression input, and is empty when
 * the destination is a fixed material output property.
 */
USTRUCT(BlueprintType)
struct FMaterialInputSource
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "MaterialToolset")
	FString InputName;

	UPROPERTY(BlueprintReadWrite, Category = "MaterialToolset")
	TObjectPtr<UMaterialExpression> Expression = nullptr;

	UPROPERTY(BlueprintReadWrite, Category = "MaterialToolset")
	FString OutputName;
};

/**
 * Creates and edits Material and MaterialFunction assets: their expression graphs, parameter
 * groups, and compiled output.
 */
UCLASS(BlueprintType, MinimalAPI)
class UMaterialToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Creates a new empty Material asset.
	 *
	 * Warning: Each new Material increases shader compile times. Prefer creating a
	 * MaterialInstance from an existing Material where possible.
	 * @param FolderPath The content-browser path to the folder for the new asset.
	 * @param AssetName The name of the new asset.
	 * @return The newly created Material.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialToolset")
	static UMaterial* CreateMaterial(const FString& FolderPath, const FString& AssetName);

	/**
	 * Creates a new empty MaterialFunction asset.
	 * @param FolderPath The content-browser path to the folder for the new asset.
	 * @param AssetName The name of the new asset.
	 * @return The newly created MaterialFunction.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialToolset")
	static UMaterialFunction* CreateFunction(const FString& FolderPath, const FString& AssetName);

	/**
	 * Creates a new empty MaterialParameterCollection (MPC) asset.
	 *
	 * An MPC holds named Scalar and Vector parameters with default values that materials can
	 * reference at runtime without recompiling shaders.
	 * @param FolderPath The content-browser path to the folder for the new asset.
	 * @param AssetName The name of the new asset.
	 * @return The newly created MaterialParameterCollection.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialToolset")
	static UMaterialParameterCollection* CreateParameterCollection(const FString& FolderPath, const FString& AssetName);

	/**
	 * Returns MaterialExpression subclasses valid for the given context.
	 *
	 * Use the results with AddExpression. Pass a search string to filter by name, e.g.
	 * "Multiply" or "Parameter".
	 * @param MaterialOrFunction The Material or MaterialFunction to filter by context.
	 * @param Search Optional case-insensitive substring filter on the class path.
	 * @return Matching MaterialExpression subclass paths.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialToolset")
	static TArray<FSoftClassPath> ListExpressionClasses(UObject* MaterialOrFunction, const FString& Search = TEXT(""));

	/**
	 * Adds a new expression node to a Material or MaterialFunction graph.
	 * @param MaterialOrFunction The Material or MaterialFunction to add the expression to.
	 * @param ExpressionClass The type of expression node to create.
	 * @param X Horizontal position in the graph editor.
	 * @param Y Vertical position in the graph editor.
	 * @return The newly created MaterialExpression node.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialToolset")
	static UMaterialExpression* AddExpression(UObject* MaterialOrFunction, UClass* ExpressionClass, int32 X = 0, int32 Y = 0);

	/**
	 * Removes an expression node from a Material or MaterialFunction graph.
	 * @param MaterialOrFunction The Material or MaterialFunction that owns the expression.
	 * @param Expression The expression node to remove.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialToolset")
	static void DeleteExpression(UObject* MaterialOrFunction, UMaterialExpression* Expression);

	/**
	 * Returns all expression nodes in a Material or MaterialFunction graph.
	 * @param MaterialOrFunction The Material or MaterialFunction to query.
	 * @return All MaterialExpression nodes in the graph.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialToolset")
	static TArray<UMaterialExpression*> GetExpressions(UObject* MaterialOrFunction);

	/**
	 * Automatically arranges all expression nodes in a Material or MaterialFunction graph.
	 * @param MaterialOrFunction The Material or MaterialFunction whose graph should be tidied.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialToolset")
	static void LayoutExpressions(UObject* MaterialOrFunction);

	/**
	 * Returns the unique parameter group names defined in a Material or MaterialFunction.
	 *
	 * Parameters are organised into groups in the Material Instance editor. This returns the
	 * distinct set of group names found across all parameter expressions in the graph. The empty
	 * string represents parameters that have not been assigned to a named group.
	 * @param MaterialOrFunction The Material or MaterialFunction to query.
	 * @return A sorted list of unique group names.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialToolset")
	static TArray<FString> ListParameterGroups(UObject* MaterialOrFunction);

	/**
	 * Renames a parameter group across all parameter expressions in a Material or
	 * MaterialFunction.
	 *
	 * All parameters currently in OldName will be moved to NewName. If NewName already exists,
	 * the parameters are merged into it.
	 *
	 * Note: triggers an internal recompile; no separate call to Recompile is needed.
	 * @param MaterialOrFunction The Material or MaterialFunction to modify.
	 * @param OldName The current name of the group to rename.
	 * @param NewName The new name for the group.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialToolset")
	static void RenameParameterGroup(UObject* MaterialOrFunction, const FString& OldName, const FString& NewName);

	/**
	 * Removes a parameter group, ungrouping all parameters that belong to it.
	 *
	 * The parameter expressions themselves are not deleted - only their group assignment is
	 * cleared.
	 *
	 * Note: triggers an internal recompile; no separate call to Recompile is needed.
	 * @param MaterialOrFunction The Material or MaterialFunction to modify.
	 * @param GroupName The name of the group to delete.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialToolset")
	static void DeleteParameterGroup(UObject* MaterialOrFunction, const FString& GroupName);

	/**
	 * Returns the names of all input pins on a material expression node.
	 *
	 * Use these names as ToInputName when calling ConnectExpressions.
	 * @param Expression The expression node to query.
	 * @return The input pin names available on the expression.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialToolset")
	static TArray<FString> GetExpressionInputNames(UMaterialExpression* Expression);

	/**
	 * Returns the names of all output pins on a material expression node.
	 *
	 * Use these names as FromOutputName when calling ConnectExpressions or ConnectToOutput. The
	 * empty string represents the default (first) output of nodes that expose only an unnamed
	 * output.
	 * @param Expression The expression node to query.
	 * @return The output pin names available on the expression.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialToolset")
	static TArray<FString> GetExpressionOutputNames(UMaterialExpression* Expression);

	/**
	 * Connects an expression node's output pin to another expression node's input pin.
	 * @param FromExpression The expression providing the output value.
	 * @param FromOutputName The output pin name. Pass an empty string to use the default (first)
	 *        output.
	 * @param ToExpression The expression receiving the input.
	 * @param ToInputName The input pin name to connect to. Use GetExpressionInputNames to
	 *        discover valid names.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialToolset")
	static void ConnectExpressions(
		UMaterialExpression* FromExpression, const FString& FromOutputName,
		UMaterialExpression* ToExpression, const FString& ToInputName);

	/**
	 * Disconnects the input pin of an expression node, removing whatever is connected to it.
	 * @param ToExpression The expression whose input pin should be disconnected.
	 * @param ToInputName The input pin name to disconnect. Use GetExpressionInputNames to
	 *        discover valid names. Pass an empty string to disconnect the first input.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialToolset")
	static void DisconnectExpressions(UMaterialExpression* ToExpression, const FString& ToInputName);

	/**
	 * Returns the current wiring of each input pin on a material expression.
	 *
	 * Use after building or modifying a graph to verify the wiring matches expectations.
	 * @param MaterialOrFunction The Material or MaterialFunction that owns the expression.
	 * @param Expression The expression whose input wiring to read.
	 * @return One entry per input pin, in declaration order matching GetExpressionInputNames.
	 *         The Expression field is null for unwired pins.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialToolset")
	static TArray<FMaterialInputSource> GetExpressionInputs(UObject* MaterialOrFunction, UMaterialExpression* Expression);

	/**
	 * Returns the expression and output pin feeding a material output property.
	 *
	 * Use to inspect what drives MP_EmissiveColor, MP_Opacity, MP_BaseColor, etc.
	 * @param Material The Material to query.
	 * @param MaterialProperty The material output property.
	 * @return A MaterialInputSource with InputName empty. Its Expression field is null when the
	 *         output property is disconnected.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialToolset")
	static FMaterialInputSource GetPropertyInput(UMaterial* Material, EMaterialProperty MaterialProperty);

	/**
	 * Connects an expression node's output to one of the material's output properties.
	 * @param Expression The expression whose output will drive the property.
	 * @param OutputName The output pin name. Pass an empty string to use the default (first)
	 *        output.
	 * @param MaterialProperty The material output property to connect to.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialToolset")
	static void ConnectToOutput(UMaterialExpression* Expression, const FString& OutputName, EMaterialProperty MaterialProperty);

	/**
	 * Disconnects the expression currently connected to a material output property.
	 * @param Material The Material to modify.
	 * @param MaterialProperty The material output property to disconnect.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialToolset")
	static void DisconnectFromOutput(UMaterial* Material, EMaterialProperty MaterialProperty);

	/**
	 * Deletes all expression nodes not connected to any material output.
	 *
	 * Useful for cleaning up a material graph after reorganising or after the AI has added
	 * experimental nodes that were later abandoned.
	 *
	 * Note: triggers no recompile - call Recompile afterwards if needed.
	 * @param Material The Material to clean up.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialToolset")
	static void DeleteUnusedExpressions(UMaterial* Material);

	/**
	 * Recompiles a Material or MaterialFunction after edits.
	 *
	 * For MaterialFunctions, also recompiles any Materials that reference the function.
	 *
	 * Call this once after a set of graph modifications is complete - after adding or deleting
	 * expressions, making connections, or changing expression properties such as parameter names
	 * or default values.
	 * @param MaterialOrFunction The Material or MaterialFunction to recompile.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MaterialToolset")
	static void Recompile(UObject* MaterialOrFunction);

	/**
	 * Returns compiled shader statistics for a Material or MaterialInstance on the current
	 * shader platform: instruction counts, texture-sample counts, and sampler usage.
	 * @param Material The Material or MaterialInstance to measure.
	 * @return A map of integer stats: num_pixel_shader_instructions, num_vertex_shader_instructions,
	 *         num_samplers, num_pixel_texture_samples, num_vertex_texture_samples,
	 *         num_virtual_texture_samples, num_uv_scalars, num_interpolator_scalars.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialToolset")
	static TMap<FString, int32> GetStatistics(UMaterialInterface* Material);

	/**
	 * Returns asset data for all Materials that reference this MaterialFunction.
	 * @param MaterialFunction The MaterialFunction to query.
	 * @return Asset data for each Material that uses this function.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialToolset")
	static TArray<FAssetData> GetReferencingMaterials(UMaterialFunction* MaterialFunction);

	/**
	 * Returns a human-readable text diff between two Material assets.
	 * @param OldAssetPath Content path to the old Material.
	 * @param NewAssetPath Content path to the new Material.
	 * @return Diff text. Empty when the materials are identical.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialToolset")
	static FString DiffMaterial(const FString& OldAssetPath, const FString& NewAssetPath);

	/**
	 * Returns a human-readable text diff between two MaterialFunction assets.
	 * @param OldAssetPath Content path to the old MaterialFunction.
	 * @param NewAssetPath Content path to the new MaterialFunction.
	 * @return Diff text. Empty when the functions are identical.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MaterialToolset")
	static FString DiffFunction(const FString& OldAssetPath, const FString& NewAssetPath);

private:
	/**
	 * Casts MaterialOrFunction to UMaterial or UMaterialFunction and invokes the matching
	 * callback, forwarding its result. Raises and returns an unset value for any other type -
	 * callers must check IsSet() before using the result, since a set value of a pointer type
	 * may itself legitimately be null.
	 */
	template <typename TResult, typename TOnMaterial, typename TOnFunction>
	static TOptional<TResult> Dispatch(UObject* MaterialOrFunction, TOnMaterial OnMaterial, TOnFunction OnFunction)
	{
		if (UMaterial* Material = Cast<UMaterial>(MaterialOrFunction))
		{
			return TOptional<TResult>(OnMaterial(Material));
		}
		if (UMaterialFunction* Function = Cast<UMaterialFunction>(MaterialOrFunction))
		{
			return TOptional<TResult>(OnFunction(Function));
		}
		RaiseInvalidGraphTypeError(MaterialOrFunction);
		return {};
	}

	/** Void-returning overload of Dispatch. Returns false (having already raised) for any type
	 * other than UMaterial/UMaterialFunction; callers must check this before continuing. */
	template <typename TOnMaterial, typename TOnFunction>
	static bool DispatchVoid(UObject* MaterialOrFunction, TOnMaterial OnMaterial, TOnFunction OnFunction)
	{
		if (UMaterial* Material = Cast<UMaterial>(MaterialOrFunction))
		{
			OnMaterial(Material);
			return true;
		}
		if (UMaterialFunction* Function = Cast<UMaterialFunction>(MaterialOrFunction))
		{
			OnFunction(Function);
			return true;
		}
		RaiseInvalidGraphTypeError(MaterialOrFunction);
		return false;
	}

	static void RaiseInvalidGraphTypeError(UObject* MaterialOrFunction);

	/** Returns every expression node in MaterialOrFunction's graph. Empty (already raised) if
	 * MaterialOrFunction is neither a Material nor a MaterialFunction. */
	static TArray<UMaterialExpression*> GetGraphExpressions(UObject* MaterialOrFunction);

	/** Prefixes each compile error with the failing node's object path. See .cpp for details. */
	static TArray<FString> LocalizeCompileErrors(const TArray<FString>& Errors, const TArray<UMaterialExpression*>& Exprs);

	/** Renames OldName to NewName across every parameter expression in MaterialOrFunction's
	 * graph. Unset if MaterialOrFunction is neither a Material nor a MaterialFunction (already
	 * raised); otherwise true if a group was found and renamed, false if OldName wasn't found. */
	static TOptional<bool> RenameGroup(UObject* MaterialOrFunction, const FString& OldName, const FString& NewName);

	/** True for the FunctionInput/FunctionOutput expression classes, which are only valid inside a MaterialFunction. */
	static bool IsFunctionOnlyExpression(const UClass* ExpressionClass);

	/** Refreshes MaterialOrFunction's open editor, if any, to reflect a script-driven edit. */
	static void RefreshEditor(UObject* MaterialOrFunction);

	static TSharedPtr<FJsonValue> Canonicalize(UObject* Asset);

	friend class FMaterialToolsetSpec;
};
