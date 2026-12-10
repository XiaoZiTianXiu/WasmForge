// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetRegistry/AssetData.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionFunctionInput.h"
#include "Materials/MaterialExpressionCustom.h"
#include "SceneTypes.h"

#include "MaterialEditingLibrary.generated.h"

#define UE_API MATERIALEDITOR_API

class UMaterialExpressionComment;
class UMaterialExpressionMaterialFunctionCall;
class UMaterialExpressionNamedRerouteDeclaration;
class UMaterialExpressionNamedRerouteUsage;
class UMaterialFunction;
class UMaterialInstance;
class FMaterialUpdateContext;
class UMaterialInstanceConstant;
class URuntimeVirtualTexture;

USTRUCT(BlueprintType)
struct FMaterialStatistics
{
	GENERATED_BODY()

	/** Number of instructions used by most expensive vertex shader in the material */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Statistics)
	int32 NumVertexShaderInstructions = 0;

	/** Number of instructions used by most expensive pixel shader in the material */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Statistics)
	int32 NumPixelShaderInstructions = 0;

	/** Number of samplers required by the material */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Statistics)
	int32 NumSamplers = 0;

	/** Number of textures sampled by the vertex shader */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Statistics)
	int32 NumVertexTextureSamples = 0;

	/** Number of textures sampled by the pixel shader */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Statistics)
	int32 NumPixelTextureSamples = 0;

	/** Number of virtual textures sampled */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Statistics)
	int32 NumVirtualTextureSamples = 0;

	/** Number of interpolator scalars required for UVs */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Statistics)
	int32 NumUVScalars = 0;

	/** Number of interpolator scalars required for user-defined interpolators */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Statistics)
	int32 NumInterpolatorScalars = 0;
};

/** This struct represents a single shader in a material. */
USTRUCT(BlueprintType)
struct FDebugShaderInfo
{
	GENERATED_BODY()

	/** Name of the vertex factory that this shader belongs to.  Could be NAME_None for material-only shaders. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Statistics)
	FName VertexFactoryName;

	/** Name of the shader type for this shader */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category=Statistics)
	FName ShaderTypeName;
};

/** A material function listed in the Material Editor's function palette. Python reads the fields with get_editor_property, e.g. entry.get_editor_property("caption"). */
USTRUCT()
struct FMaterialFunctionLibraryEntry
{
	GENERATED_BODY()

	/** The function asset. Listing does not load it; call get_asset() to load it before passing it to CreateMaterialFunctionCall. */
	UPROPERTY(EditAnywhere, Category=MaterialFunction)
	FAssetData Asset;

	/** Title shown on the node: the function's UserExposedCaption, or its asset name when that is empty. */
	UPROPERTY(EditAnywhere, Category=MaterialFunction)
	FString Caption;

	/** Palette categories the function is listed under. "Uncategorized" when the function sets none. */
	UPROPERTY(EditAnywhere, Category=MaterialFunction)
	TArray<FText> Categories;

	UPROPERTY(EditAnywhere, Category=MaterialFunction)
	FText Description;
};

/** One input pin of a material function, as it appears on a MaterialFunctionCall node. Python reads the fields with get_editor_property, e.g. pin.get_editor_property("name"). */
USTRUCT()
struct FMaterialFunctionInputInfo
{
	GENERATED_BODY()

	/** Pin name, as accepted by ConnectMaterialExpressions and returned by GetMaterialExpressionInputNames. */
	UPROPERTY(EditAnywhere, Category=MaterialFunction)
	FName Name;

	UPROPERTY(EditAnywhere, Category=MaterialFunction)
	FString Description;

	UPROPERTY(EditAnywhere, Category=MaterialFunction)
	TEnumAsByte<EFunctionInputType> InputType = FunctionInput_Scalar;

	/** Whether the pin may be left unconnected. A required pin left unconnected fails the material's compile. */
	UPROPERTY(EditAnywhere, Category=MaterialFunction)
	bool bOptional = false;

	/**
	 * Value an optional pin takes when left unconnected. Ignored when bDefaultIsExpression is true, and for texture,
	 * bool and attribute inputs, whose default comes from the expression wired into the function's input node.
	 */
	UPROPERTY(EditAnywhere, Category=MaterialFunction)
	FVector4 DefaultValue = FVector4(0.0, 0.0, 0.0, 0.0);

	/** Whether an optional pin left unconnected takes its value from an expression inside the function instead of DefaultValue. */
	UPROPERTY(EditAnywhere, Category=MaterialFunction)
	bool bDefaultIsExpression = false;
};

/** One output pin of a material function, as it appears on a MaterialFunctionCall node. Python reads the fields with get_editor_property, e.g. pin.get_editor_property("name"). */
USTRUCT()
struct FMaterialFunctionOutputInfo
{
	GENERATED_BODY()

	/** Pin name, as accepted by ConnectMaterialExpressions and returned by GetMaterialExpressionOutputNames. */
	UPROPERTY(EditAnywhere, Category=MaterialFunction)
	FName Name;

	UPROPERTY(EditAnywhere, Category=MaterialFunction)
	FString Description;
};

/** Blueprint library for creating/editing Materials */
UCLASS(MinimalAPI)
class UMaterialEditingLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:

	/**
	*	Create a new material expression node within the supplied material, optionally specifying asset to use
	*	@note	If a MaterialFunction and Material are specified, expression is added to Material and not MaterialFunction, assuming Material is a preview that will be copied to Function later by user.
	*	@param	Material					Material asset to add an expression to
	*	@param	MaterialFunction			Specified if adding an expression to a MaterialFunction, used as Outer for new expression object
	*	@param	SelectedAsset				If specified, new node will attempt to use this asset, if of the appropriate type (e.g. Texture for a TextureSampler)
	*	@param	ExpressionClass				Class of expression to add
	*	@param	NodePosX					X position of new expression node
	*	@param	NodePosY					Y position of new expression node
	*	@param	bAllowMarkingPackageDirty	Packages can't be marked dirty outside of the game thread. If this is false, package will need to be dirtied through other means. 
	*/
	static UE_API UMaterialExpression* CreateMaterialExpressionEx(UMaterial* Material, UMaterialFunction* MaterialFunction, TSubclassOf<UMaterialExpression> ExpressionClass,
		UObject* SelectedAsset = nullptr, int32 NodePosX = 0, int32 NodePosY = 0, bool bAllowMarkingPackageDirty = true);

	/**
	*	Rebuilds dependent Material Instance Editors
	*	@param	BaseMaterial	Material that MaterialInstance must be based on for Material Instance Editor to be rebuilt
	*/
	static UE_API void RebuildMaterialInstanceEditors(UMaterial* BaseMaterial);

	/**
	*	Rebuilds dependent Material Instance Editors
	*	@param	BaseMaterial	Material that MaterialInstance must be based on for Material Instance Editor to be rebuilt
	*/
	static UE_API void RebuildMaterialInstanceEditors(UMaterialFunction* BaseFunction);

	/**
	 *	Refresh an open Material Editor's preview from its source asset. Call after script-driven edits
	 *	so the editor reflects the change. No-op if no editor is open for the asset. Discards any
	 *	in-editor edits not yet applied back to the asset.
	 *	@param	Material	Material whose open editor should be refreshed.
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void RefreshMaterialEditor(UMaterial* Material);

	/**
	 *	Refresh an open Material Function Editor's preview from its source asset. Same semantics as
	 *	RefreshMaterialEditor.
	 *	@param	MaterialFunction	MaterialFunction whose open editor should be refreshed.
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void RefreshMaterialFunctionEditor(UMaterialFunction* MaterialFunction);

	/**
	 *	Refresh an open Material Instance Editor's parameter and inheritance views. Call after
	 *	script-driven edits so the editor reflects the change. No-op if no editor is open for
	 *	the instance.
	 *	@param	Instance	Material Instance whose open editor should be refreshed.
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void RefreshMaterialInstanceEditor(UMaterialInstanceConstant* Instance);

	///////////// MATERIAL EDITING

	/** returns the Expressions contained in this Material Function. Does not include nested Expressions. */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API TArray<UMaterialExpression*> GetMaterialFunctionExpressions(const UMaterialFunction* MaterialFunction);

	/** returns the Expressions contained in this Material. Does not include nested Expressions. */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API TArray<UMaterialExpression*> GetMaterialExpressions(const UMaterial* Material);

	/** Returns number of material expressions in the supplied material */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API int32 GetNumMaterialExpressions(const UMaterial* Material);


	/** Delete all material expressions in the supplied material */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void DeleteAllMaterialExpressions(UMaterial* Material);

	/** Delete a specific expression from a material. Will disconnect from other expressions. */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void DeleteMaterialExpression(UMaterial* Material, UMaterialExpression* Expression);

	/** Delete all expressions not reachable from any material output. Call recompile afterwards. */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void DeleteUnusedExpressions(UMaterial* Material);

	/** 
	 *	Create a new material expression node within the supplied material 
	 *	To call a material function, use CreateMaterialFunctionCall, which also creates the node's pins.
	 *	@param	Material			Material asset to add an expression to
	 *	@param	ExpressionClass		Class of expression to add
	 *	@param	NodePosX			X position of new expression node
	 *	@param	NodePosY			Y position of new expression node
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API UMaterialExpression* CreateMaterialExpression(UMaterial* Material, TSubclassOf<UMaterialExpression> ExpressionClass, int32 NodePosX=0, int32 NodePosY=0);

	/** 
	 *	Duplicates the provided material expression adding it to the same material / material function, and copying parameters.
	 *  Note: Does not duplicate transient properties (Ex: GraphNode).
	 *
	 *	@param	Material			Material asset to add an expression to
	 *	@param	MaterialFunction	Specified if adding an expression to a MaterialFunction, used as Outer for new expression object
	 *	@param	SourceExpression	Expression to be duplicated
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API UMaterialExpression* DuplicateMaterialExpression(UMaterial* Material, UMaterialFunction* MaterialFunction, UMaterialExpression* Expression);

	/** 
	 *	Enable a particular usage for the supplied material (e.g. SkeletalMesh, ParticleSprite etc)
	 *	@param	Material			Material to change usage for
	 *	@param	Usage				New usage type to enable for this material
	 *	@param	bNeedsRecompile		Returned to indicate if material needs recompiling after this change
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing", meta = (DeprecatedFunction, DeprecationMessage = "Use SetBaseMaterialUsage instead"))
	static UE_API bool SetMaterialUsage(UMaterial* Material, EMaterialUsage Usage, bool& bNeedsRecompile);

	/**
	 *	Check if a particular usage is enabled for the supplied material (e.g. SkeletalMesh, ParticleSprite etc)
	 *	@param	Material			Material to check usage for
	 *	@param	Usage				Usage type to check for this material
	 */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API bool HasMaterialUsage(UMaterialInterface* Material, EMaterialUsage Usage);

	/** 
	 *	Enable or disable a particular usage for the supplied material
	 *	@param	Material			Material to change usage for
	 *	@param	Usage				Usage type
	 *	@param	bValue				Whether to enable the usage
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void SetBaseMaterialUsage(UMaterial* Material, EMaterialUsage Usage, bool bValue = true);

	/**
	 *	Check if a if the supplied material instance has an override for the particular usage
	 *	@param	MaterialInstance	Material instance to check override for
	 *	@param	Usage				Usage type to check for this material
	 */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static bool HasMaterialUsageOverride(UMaterialInstanceConstant* MaterialInstance, EMaterialUsage Usage);

	/** 
	 *	Set the material usage override for the supplied material instance
	 *	@param	MaterialInstance	Material instance to change usage for
	 *	@param	Usage				Usage type
	 *	@param	bOverride			Whether to enable the override (set to false to default to Parent setting)
	 *	@param	bValue				Whether to enable the usage (only if bOverride is true)
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void SetMaterialUsageOverride(UMaterialInstanceConstant* MaterialInstance, EMaterialUsage Usage, bool bOverride = true, bool bValue = true);

	/** 
	 *	Connect a material expression output to one of the material property inputs (e.g. diffuse color, opacity etc)
	 *	@param	FromExpression		Expression to make connection from
	 *	@param	FromOutputName		Name of output of FromExpression to make connection from, as ConnectMaterialExpressions takes it.
	 *								Leave empty to use first output.
	 *	@param	Property			Property input on material to make connection to
	 *	@return	true if the connection was made. false, with nothing connected, if FromExpression is null or not in a Material,
	 *			or if FromExpression has no output named FromOutputName. Raises, and returns false, if the material has no
	 *			input for Property.
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool ConnectMaterialProperty(UMaterialExpression* FromExpression, FString FromOutputName, EMaterialProperty Property);

	/**
	 *	Create connection between two material expressions
	 *	@param	FromExpression		Expression to make connection from
	 *	@param	FromOutputName		Name of output of FromExpression to make connection from, as listed by
	 *								GetMaterialExpressionOutputNames, ignoring case (e.g. "RGB" or "A" on a VertexColor).
	 *								Leave empty to use first output.
	 *	@param	ToExpression		Expression to make connection to
	 *	@param	ToInputName			Name of input of ToExpression to make connection to, as listed by GetMaterialExpressionInputNames.
	 *								The full property name of a shortened pin also works (e.g. "Coordinates" for "UVs"). Leave empty to use first input.
	 *	@return	true if the connection was made. false, with nothing connected, if either expression is null, if FromExpression
	 *			has no output named FromOutputName, or if ToExpression has no input named ToInputName.
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool ConnectMaterialExpressions(UMaterialExpression* FromExpression, FString FromOutputName, UMaterialExpression* ToExpression, FString ToInputName);

	/**
	 *	Disconnect the input pin of a material expression, removing whatever is currently connected to it.
	 *	@param	ToExpression	Expression whose input pin should be disconnected
	 *	@param	ToInputName		Name of the input pin to disconnect, as accepted by ConnectMaterialExpressions.
	 *	@return	true if a connection was broken, false if the pin was already disconnected or not found
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool DisconnectMaterialExpressions(UMaterialExpression* ToExpression, FString ToInputName);

	/**
	 *	Disconnect the expression node currently connected to a material property input (e.g. base color, roughness).
	 *	@param	Material	Material asset to modify
	 *	@param	Property	Property input on material to disconnect
	 *	@return	true if a connection was broken, false if the input was already disconnected
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool DisconnectMaterialProperty(UMaterial* Material, EMaterialProperty Property);

	/**
	 *	Trigger a recompile of a material. Must be performed after making changes to the graph to have changes reflected.
	 *	Blocks until the material's shader map finishes compiling, so that errors raised by the shader compiler are
	 *	reported alongside translation errors. If the editor has no renderer (-nullrhi, or a commandlet without
	 *	-AllowCommandletRendering), the graph changes still reach the material and its instances, and then a script
	 *	error is raised, since materials are never compiled there.
	 *  @return Any compiler error messages produced during compilation. Empty if compilation succeeded.
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API TArray<FString> RecompileMaterial(UMaterial* Material);

	/**
	 *	Returns the expression that produced each error from the most recent RecompileMaterial call,
	 *	index-aligned with that call's returned error array. An entry is null for a material-level
	 *	error with no owning node. Empty when the material has no cached resource. Raises a script error
	 *	if the editor has no renderer, since materials are never compiled there.
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API TArray<UMaterialExpression*> GetMaterialErrorExpressions(UMaterial* Material);

	/** Item complete callback for use when processing arrays of items. Allows higher level to tick UI etc. */
	DECLARE_DELEGATE(FOnItemComplete)

	/** 
	 *	Trigger a recompile of an array of materials.
	 * 	Faster than individual calls to RecompileMaterial().
	 *  Calls OnItemComplete after each material is processed.
	 */
	static UE_API void RecompileMaterials(TArray<UMaterial*>& Materials, FOnItemComplete const& OnItemComplete);

	/**
	 * Flattens shader type info into a flat list of individual shader entries,
	 * stripping the per-type grouping from FDebugShaderTypeInfo.
	 *
	 * @param InShaderTypeInfos  Grouped shader type information (e.g., from GetDebugShaderTypeInfo)
	 * @return Flat array of all individual FDebugShaderInfo across all types
	 */
	static UE_API TArray<FDebugShaderInfo> GetShaderInfoFromTypeInfo(const TArray<FDebugShaderTypeInfo>& InShaderTypeInfos);

	/**
	 *	Layouts the expressions in a grid pattern
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void LayoutMaterialExpressions(UMaterial* Material);

	/** Get the default scalar (float) parameter value from a Material */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API float GetMaterialDefaultScalarParameterValue(UMaterial* Material, FName ParameterName);


	/** Get the default texture parameter value from a Material  */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API UTexture* GetMaterialDefaultTextureParameterValue(UMaterial* Material, FName ParameterName);

	/** Get the default vector parameter value from a Material */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API FLinearColor GetMaterialDefaultVectorParameterValue(UMaterial* Material, FName ParameterName);

	/** Get the default static switch parameter value from a Material */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API bool GetMaterialDefaultStaticSwitchParameterValue(UMaterial* Material, FName ParameterName);

	/** Get the set of selected nodes from an active material editor */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API TSet<UObject*> GetMaterialSelectedNodes(UMaterial* Material);

	/** Get the node providing the output for a given material property from an active material editor */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API UMaterialExpression* GetMaterialPropertyInputNode(UMaterial* Material, EMaterialProperty Property);

	/** Get the node output name providing the output for a given material property from an active material editor */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API FString GetMaterialPropertyInputNodeOutputName(UMaterial* Material, EMaterialProperty Property);

	/**
	 * Get the array of input pin names for a material expression, as ConnectMaterialExpressions accepts them. These are the
	 * shortened names the graph shows (e.g. "UVs"), or the property name for a pin the graph shows unnamed (e.g. "Input").
	 * For a MaterialFunctionCall, GetMaterialFunctionInputs also gives each pin's type and whether it is optional.
	 */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API TArray<FString> GetMaterialExpressionInputNames(UMaterialExpression* MaterialExpression);

	/** Get the array of input pin types for a material expression */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API TArray<int32> GetMaterialExpressionInputTypes(UMaterialExpression* MaterialExpression);

	/**
	 * Get the array of output pin names for a material expression, as ConnectMaterialExpressions accepts them. An output with
	 * no name of its own goes by the channels it masks: R, G, B or A for one channel and RGB for the first three, so a
	 * VertexColor lists RGB, R, G, B, A. Any other output with no name gives "", such as a Constant's only output.
	 * For a MaterialFunctionCall, GetMaterialFunctionOutputs also gives each pin's description.
	 */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API TArray<FString> GetMaterialExpressionOutputNames(UMaterialExpression* MaterialExpression);

	/** Get the set of nodes acting as inputs to a node from an active material editor */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API TArray<UMaterialExpression*> GetInputsForMaterialExpression(UMaterial* Material, UMaterialExpression* MaterialExpression);

	/** Get the set of nodes acting as inputs to a node in a material function graph */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API TArray<UMaterialExpression*> GetInputsForMaterialFunctionExpression(UMaterialFunction* MaterialFunction, UMaterialExpression* MaterialExpression);

	/**
	 * Get the name of the InputNode output wired into MaterialExpression. If InputNode feeds several input pins of
	 * MaterialExpression, this reports the first of them only; GetInputNodeOutputNamesForMaterialExpression reports every pin.
	 * Returns false if InputNode feeds no input pin of MaterialExpression.
	 */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API bool GetInputNodeOutputNameForMaterialExpression(UMaterialExpression* MaterialExpression, UMaterialExpression* InputNode, FString& OutputName);

	/**
	 * Returns, for each input pin of MaterialExpression, the name of the source output wired into it, in the order of
	 * GetMaterialExpressionInputNames and GetInputsForMaterialExpression. Each name is one GetMaterialExpressionOutputNames
	 * lists for the source. An unwired pin gives "", and so does a pin wired to an output that has no name, such as a
	 * Constant's only output; GetInputsForMaterialExpression tells the two apart. Works for nodes in a Material or a
	 * MaterialFunction.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API TArray<FString> GetInputNodeOutputNamesForMaterialExpression(UMaterialExpression* MaterialExpression);

	/** Get the position of the MaterialExpression node. */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API void GetMaterialExpressionNodePosition(UMaterialExpression* MaterialExpression, int32& NodePosX, int32& NodePosY);

	/**
	 * Position of the material's output (root) node in the graph. Raises if Material is null.
	 * In Python the outputs come back as the tuple (x, y).
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API void GetMaterialRootNodePosition(UMaterial* Material, int32& OutX, int32& OutY);

	/**
	 * Moves the material's output (root) node, and marks the material's package dirty. If a Material Editor is open
	 * on the material, its graph shows the node at the new position too. Raises if Material is null.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API void SetMaterialRootNodePosition(UMaterial* Material, int32 X, int32 Y);

	/** Get the list of textures used by a material */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing", meta = (DeprecatedFunction, DeprecationMessage = "Use GetMaterialUsedTextures instead since it works with Material Instances."))
	static UE_API TArray<UTexture*> GetUsedTextures(UMaterial* Material);

	/** Get the list of textures used by a material */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API TArray<UTexture*> GetMaterialUsedTextures(UMaterialInterface* MaterialInterface);
	
	//////// MATERIAL FUNCTION EDITING

	/** Returns number of material expressions in the supplied material */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API int32 GetNumMaterialExpressionsInFunction(const UMaterialFunction* MaterialFunction);

	/**
	*	Create a new material expression node within the supplied material function
	*	@param	MaterialFunction	Material function asset to add an expression to
	*	@param	ExpressionClass		Class of expression to add
	*	@param	NodePosX			X position of new expression node
	*	@param	NodePosY			Y position of new expression node
	*/
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API UMaterialExpression* CreateMaterialExpressionInFunction(UMaterialFunction* MaterialFunction, TSubclassOf<UMaterialExpression> ExpressionClass, int32 NodePosX = 0, int32 NodePosY = 0);

	/** Delete all material expressions in the supplied material function */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void DeleteAllMaterialExpressionsInFunction(UMaterialFunction* MaterialFunction);

	/** Delete a specific expression from a material function. Will disconnect from other expressions. */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void DeleteMaterialExpressionInFunction(UMaterialFunction* MaterialFunction, UMaterialExpression* Expression);

	/**
	 *	Update a Material Function after edits have been made.
	 *	Will recompile any Materials that use the supplied Material Function.
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing", meta = (HidePin = "PreviewMaterial"))
	static UE_API void UpdateMaterialFunction(UMaterialFunctionInterface* MaterialFunction, UMaterial* PreviewMaterial = nullptr);

	/**
	 *	Update an array of Material Functions after edits have been made.
	 *	Will recompile any Materials that use the supplied Material Function.
	 *  Faster than individual calls to UpdateMaterialFunction().
	 *  Calls OnItemComplete after each material function is processed.
	 */
	static UE_API void UpdateMaterialFunctions(TArray<UMaterialFunctionInterface*>& MaterialFunctions, FOnItemComplete const& OnItemComplete);

	/**
	 *	Layouts the expressions in a grid pattern
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void LayoutMaterialFunctionExpressions(UMaterialFunction* MaterialFunction);

	//////// MATERIAL INSTANCE CONSTANT EDITING

	/** Set the parent Material or Material Instance to use for this Material Instance */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void SetMaterialInstanceParent(UMaterialInstanceConstant* Instance, UMaterialInterface* NewParent);

	/** Clears all material parameters set by this Material Instance */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void ClearAllMaterialInstanceParameters(UMaterialInstanceConstant* Instance);


	/** Get the current scalar (float) parameter value from a Material Instance */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API float GetMaterialInstanceScalarParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter);

	/**
	 * Set the scalar (float) parameter value for a Material Instance. Parameter existence is not validated.
	 * @return true for a non-null instance, including unchanged values; false for a null instance.
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool SetMaterialInstanceScalarParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, float Value, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter);


	/** Get the current texture parameter value from a Material Instance */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API UTexture* GetMaterialInstanceTextureParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter);

	/**
	 * Set the texture parameter value for a Material Instance. Parameter existence is not validated.
	 * @return true for a non-null instance, including unchanged values; false for a null instance.
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool SetMaterialInstanceTextureParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, UTexture* Value, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter);


	/** Get the current texture parameter value from a Material Instance */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API URuntimeVirtualTexture* GetMaterialInstanceRuntimeVirtualTextureParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter);

	/**
	 * Set the runtime virtual texture parameter value for a Material Instance. Parameter existence is not validated.
	 * @return true for a non-null instance, including unchanged values; false for a null instance.
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool SetMaterialInstanceRuntimeVirtualTextureParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, URuntimeVirtualTexture* Value, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter);


	/** Get the current texture parameter value from a Material Instance */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API USparseVolumeTexture* GetMaterialInstanceSparseVolumeTextureParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter);

	/**
	 * Set the sparse volume texture parameter value for a Material Instance. Parameter existence is not validated.
	 * @return true for a non-null instance, including unchanged values; false for a null instance.
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool SetMaterialInstanceSparseVolumeTextureParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, USparseVolumeTexture* Value, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter);

	/** Get the current toon profile parameter value from a Material Instance */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API UToonProfile* GetMaterialInstanceToonProfileParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter);

	/** Set the current toon profile parameter value for a Material Instance */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool SetMaterialInstanceToonProfileParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, UToonProfile* Value, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter);

	/** Get the current vector parameter value from a Material Instance */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API FLinearColor GetMaterialInstanceVectorParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter);

	/**
	 * Set the vector parameter value for a Material Instance. Parameter existence is not validated.
	 * @return true for a non-null instance, including unchanged values; false for a null instance.
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool SetMaterialInstanceVectorParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, FLinearColor Value, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter);

	/** Get the current static switch parameter value from a Material Instance */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API bool GetMaterialInstanceStaticSwitchParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter);

	/**
	 * Set the static switch parameter value for a Material Instance. Parameter existence is not validated.
	 * @return true for a non-null instance, including unchanged values; false for a null instance.
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool SetMaterialInstanceStaticSwitchParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, bool Value, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter, bool bUpdateMaterialInstance = true);

	/**
	 *	Check whether a parameter is overridden in this Material Instance.
	 *	@param	Instance		Material Instance to query
	 *	@param	ParameterName	Name of the parameter
	 *	@param	Association		Parameter association type
	 *	@return Whether the parameter is overridden in this instance
	 */
	UFUNCTION(BlueprintPure, Category = "MaterialEditing")
	static UE_API bool IsMaterialInstanceParameterOverridden(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter);

	/**
	 *	Set whether a parameter override is enabled in this Material Instance.
	 *	@param	Instance		Material Instance to modify
	 *	@param	ParameterName	Name of the parameter
	 *	@param	bOverride		Whether the parameter should be overridden
	 *	@param	Association		Parameter association type
	 *	@return Whether the operation succeeded (false if Instance is null or the parameter was not found)
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool SetMaterialInstanceParameterOverride(UMaterialInstanceConstant* Instance, FName ParameterName, bool bOverride, EMaterialParameterAssociation Association = EMaterialParameterAssociation::GlobalParameter);

	/** Called after making modifications to a Material Instance to recompile shaders etc. */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void UpdateMaterialInstance(UMaterialInstanceConstant* Instance);

	/** Gets all direct child mat instances */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void GetChildInstances(UMaterialInterface* Parent, TArray<FAssetData>& ChildInstances);

	/** Gets all materials that use a material function */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void GetMaterialsReferencingFunction(UMaterialFunction* InFunction, TArray<FAssetData>& OutMaterials);

	/** Gets all scalar parameter names */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void GetScalarParameterNames(UMaterialInterface* Material, TArray<FName>& ParameterNames);

	/** Gets all vector parameter names */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void GetVectorParameterNames(UMaterialInterface* Material, TArray<FName>& ParameterNames);

	/** Gets all texture parameter names */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void GetTextureParameterNames(UMaterialInterface* Material, TArray<FName>& ParameterNames);

	/** Gets all static switch parameter names */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API void GetStaticSwitchParameterNames(UMaterialInterface* Material, TArray<FName>& ParameterNames);
	
	/**
	*	Returns the path of the asset where the parameter originated, as well as true/false if it was found
	*	@param	Material	The material or material instance you want to look up a parameter from
	*	@param	ParameterName		The parameter name
	*	@param	ParameterSource		The soft object path of the asset the parameter originates in 
	*	@return	Whether or not the parameter was found in this material
	*/
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool GetScalarParameterSource(UMaterialInterface* Material, const FName ParameterName, FSoftObjectPath& ParameterSource);

	/**
	*	Returns the path of the asset where the parameter originated, as well as true/false if it was found
	*	@param	Material	The material or material instance you want to look up a parameter from
	*	@param	ParameterName		The parameter name
	*	@param	ParameterSource		The soft object path of the asset the parameter originates in
	*	@return	Whether or not the parameter was found in this material
	*/
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool GetVectorParameterSource(UMaterialInterface* Material, const FName ParameterName, FSoftObjectPath& ParameterSource);

	/**
	*	Returns the path of the asset where the parameter originated, as well as true/false if it was found
	*	@param	Material	The material or material instance you want to look up a parameter from
	*	@param	ParameterName		The parameter name
	*	@param	ParameterSource		The soft object path of the asset the parameter originates in
	*	@return	Whether or not the parameter was found in this material
	*/
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool GetTextureParameterSource(UMaterialInterface* Material, const FName ParameterName, FSoftObjectPath& ParameterSource);

	/**
	 * Renames a material parameter group within the specified material.
	 *
	 * This function allows you to rename an existing parameter group in a material.
	 * It iterates all parameters within the material, finds all the one belonging
	 * to the `OldGroupName` group and switches those parameters to be in the `NewGroupName`
	 * group.  This function only affects parameters that belong to the specified group.   
	 * To remove the groups from the parameters the new group name can be 'None'.  If the 
	 * OldGroupName does not exist in the material, the function will return false.   If 
	 * the NewGroupName already exists, the parameters will be "merged" into the existing group.
	 *
	 * @param Material       The material asset in which the parameter group resides.
	 * @param OldGroupName   The current name of the parameter group to rename.
	 * @param NewGroupName   The new name to assign to the parameter group.
	 *
	 * @return true if the rename operation was successful; false otherwise.
	 * 
	 * @see RenameMaterialFunctionParameterGroup
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool RenameMaterialParameterGroup(UMaterial* Material, const FName OldGroupName, const FName NewGroupName);

	/**
	 * Renames a material parameter group within the specified material function.
	 *
	 * This function allows you to rename an existing parameter group in a material function.
	 * It iterates all parameters within the material function, finds all the one belonging
	 * to the `OldGroupName` group and switches those parameters to be in the `NewGroupName`
	 * group.  This function only affects parameters that belong to the specified group.
	 * To remove the groups from the parameters the new group name can be 'None'.  If the 
	 * OldGroupName does not exist in the material, the function will return false.   If the 
	 * NewGroupName already exists, the parameters will be "merged" into the existing group.
	 *
	 * @param MaterialFunction	The material function asset in which the parameter group resides.
	 * @param OldGroupName		The current name of the parameter group to rename.
	 * @param NewGroupName		The new name to assign to the parameter group.
	 *
	 * @return true if the rename operation was successful; false otherwise.
	 *
	 * @see RenameMaterialParameterGroup
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool RenameMaterialFunctionParameterGroup(UMaterialFunctionInterface* MaterialFunction, const FName OldGroupName, const FName NewGroupName);

	/**
	*	Returns the path of the asset where the parameter originated, as well as true/false if it was found
	*	@param	Material	The material or material instance you want to look up a parameter from
	*	@param	ParameterName		The parameter name
	*	@param	ParameterSource		The soft object path of the asset the parameter originates in
	*	@return	Whether or not the parameter was found in this material
	*/
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API bool GetStaticSwitchParameterSource(UMaterialInterface* Material, const FName ParameterName, FSoftObjectPath& ParameterSource);

	/** Returns the number of shader types (including pipeline shader types) for the given material. */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API int32 GetNumShaderTypes(UMaterialInterface* Material);

	/** Returns a list of all the shaders contained in this material. */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API TArray<FDebugShaderInfo> ListShaders(UMaterialInterface* Material);
	
	/**
	 * Returns statistics about the given material, as last compiled. Does not recompile: call RecompileMaterial after graph edits.
	 * Raises a script error listing the compile errors, and returns zeroed statistics, if the material failed to compile.
	 * Also raises, and returns zeroed statistics, if the editor has no renderer, since materials are never compiled there.
	 */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API FMaterialStatistics GetStatistics(UMaterialInterface* Material);

	/** Returns any nanite override material for the given material */
	UFUNCTION(BlueprintCallable, Category = "MaterialEditing")
	static UE_API UMaterialInterface* GetNaniteOverrideMaterial(UMaterialInterface* Material);

	/**
	 * Adds a comment box with an explicit position and size to a Material or MaterialFunction.
	 * Raises if the asset is neither, if Width or Height is not positive, or if X + Width or Y + Height exceeds the
	 * largest 32-bit graph coordinate.
	 *
	 * This edits the asset itself. An open Material Editor works on a preview copy and does not show the change
	 * until RefreshMaterialEditor (RefreshMaterialFunctionEditor for a function) is called, which discards unsaved
	 * edits in that editor; saving from the editor first would overwrite the change. The same applies to
	 * AddCommentBoxAroundNodes, RemoveCommentBox and ResizeCommentBox.
	 *
	 * The comment is placed in the root graph. To comment nodes inside a composite's subgraph, use AddCommentBoxAroundNodes.
	 *
	 * @param	MaterialOrFunction	Material or MaterialFunction asset to add the comment to
	 * @param	Text				Comment text
	 * @param	X					Graph-space X of the top-left corner
	 * @param	Y					Graph-space Y of the top-left corner
	 * @param	Width				Graph-space width
	 * @param	Height				Graph-space height
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API UMaterialExpressionComment* AddCommentBox(UObject* MaterialOrFunction, const FString& Text, int32 X, int32 Y, int32 Width, int32 Height);

	/**
	 * Adds a comment box that encloses the given nodes, without needing an open Material Editor.
	 * Node sizes are estimated from each expression's caption and pin count, because the real sizes exist only
	 * in Slate. The estimate errs large so that the nodes stay inside; use Padding to add more room.
	 * The comment is placed in the graph that holds the nodes: the root graph or a composite's subgraph.
	 * Raises if the asset is neither a Material nor a MaterialFunction, if Nodes is empty, if a node is null,
	 * deleted or not owned by the asset, if the nodes are not all in the same graph, if Padding is negative, or if the
	 * resulting box does not fit in 32-bit graph coordinates.
	 *
	 * @param	MaterialOrFunction	Material or MaterialFunction asset that owns the nodes
	 * @param	Text				Comment text
	 * @param	Nodes				Expressions to enclose
	 * @param	Padding				Graph-space margin added on every side of the estimated bounds
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API UMaterialExpressionComment* AddCommentBoxAroundNodes(UObject* MaterialOrFunction, const FString& Text, const TArray<UMaterialExpression*>& Nodes, int32 Padding);

	/** Removes a comment box from the Material or MaterialFunction that owns it. The nodes inside are left alone. */
	UFUNCTION(meta = (PythonCallable))
	static UE_API void RemoveCommentBox(UMaterialExpressionComment* CommentBox);

	/**
	 * Sets the position and size of a comment box. Nodes are not moved.
	 * Raises if the comment has no owning Material or MaterialFunction or has been removed from it, if Width or Height
	 * is not positive, or if X + Width or Y + Height exceeds the largest 32-bit graph coordinate.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API void ResizeCommentBox(UMaterialExpressionComment* CommentBox, int32 X, int32 Y, int32 Width, int32 Height);

	/**
	 * Returns every comment box in a Material or MaterialFunction, including the ones authored in the editor and the
	 * ones inside composite subgraphs (a comment's SubgraphExpression is its composite, or None in the root graph).
	 * Editor-authored comments are stored apart from the other expressions, so GetMaterialExpressions and
	 * GetMaterialFunctionExpressions do not return them. Raises if the asset is neither a Material nor a
	 * MaterialFunction.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API TArray<UMaterialExpressionComment*> GetCommentBoxes(UObject* MaterialOrFunction);

	/**
	 * Reads the position and size of a comment box, which are otherwise not exposed to Python.
	 * Raises if the comment is null, has no owning Material or MaterialFunction, or has been removed from it.
	 * In Python the outputs come back as the tuple (x, y, width, height).
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API void GetCommentBoxBounds(UMaterialExpressionComment* CommentBox, int32& OutX, int32& OutY, int32& OutWidth, int32& OutHeight);

	/**
	 * Returns the nodes that a group-mode comment moves with it: those in the comment's graph (root or composite
	 * subgraph) whose estimated bounds lie fully inside the comment, including comment boxes nested inside it. The
	 * comment itself is not returned.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API TArray<UMaterialExpression*> GetNodesInComment(UMaterialExpressionComment* CommentBox);

	/**
	 * Returns the material functions the Material Editor's palette lists: every visible MaterialFunction asset with
	 * Expose To Library set, engine and project alike. Narrow it with each entry's Asset.package_path or Categories.
	 * No asset is loaded.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API TArray<FMaterialFunctionLibraryEntry> GetMaterialFunctionLibrary();

	/**
	 * Adds a MaterialFunctionCall node that calls Function to a Material or MaterialFunction, with its pins already
	 * created. Function can be a MaterialFunction or a MaterialFunctionInstance. Wire the node with
	 * ConnectMaterialExpressions using the names from GetMaterialFunctionInputs and GetMaterialFunctionOutputs.
	 * Raises if the asset is neither a Material nor a MaterialFunction, if Function is null or is a
	 * MaterialFunctionInstance with no parent function, or if MaterialOrFunction is a function that Function is, is an
	 * instance of, or already calls, which would make the call circular.
	 *
	 * Like AddCommentBox, this edits the asset itself, not the copy an open Material Editor works on.
	 *
	 * @param	MaterialOrFunction	Material or MaterialFunction asset to add the node to
	 * @param	Function			Material function or material function instance to call
	 * @param	NodePosX			Graph-space X of the new node
	 * @param	NodePosY			Graph-space Y of the new node
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API UMaterialExpressionMaterialFunctionCall* CreateMaterialFunctionCall(UObject* MaterialOrFunction, UMaterialFunctionInterface* Function, int32 NodePosX = 0, int32 NodePosY = 0);

	/**
	 * Returns the input pins a MaterialFunctionCall node gets when it calls Function, in pin order. The function does
	 * not need to be placed in a graph first.
	 * Raises if Function is null, or is a MaterialFunctionInstance with no parent function.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API TArray<FMaterialFunctionInputInfo> GetMaterialFunctionInputs(UMaterialFunctionInterface* Function);

	/**
	 * Returns the output pins a MaterialFunctionCall node gets when it calls Function, in pin order.
	 * Raises if Function is null, or is a MaterialFunctionInstance with no parent function.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API TArray<FMaterialFunctionOutputInfo> GetMaterialFunctionOutputs(UMaterialFunctionInterface* Function);

	/**
	 * Adds a Named Reroute Declaration node to a Material or MaterialFunction. Wire a value into it with
	 * ConnectMaterialExpressions, then read that value anywhere in the asset through usages made with
	 * CreateNamedRerouteUsage. If another declaration in the asset already has Name, the new one gets a numbered name,
	 * as in the editor; read the final name with get_editor_property("name").
	 * Raises if the asset is neither a Material nor a MaterialFunction, or if Name is None.
	 *
	 * Like AddCommentBox, this edits the asset itself, not the copy an open Material Editor works on. The same applies
	 * to CreateNamedRerouteUsage and SetNamedRerouteDeclaration.
	 *
	 * @param	MaterialOrFunction	Material or MaterialFunction asset to add the node to
	 * @param	Name				Name shown on the declaration and on its usages
	 * @param	NodeColor			Color of the declaration and of its usages
	 * @param	NodePosX			Graph-space X of the new node
	 * @param	NodePosY			Graph-space Y of the new node
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API UMaterialExpressionNamedRerouteDeclaration* CreateNamedRerouteDeclaration(UObject* MaterialOrFunction, FName Name, FLinearColor NodeColor, int32 NodePosX = 0, int32 NodePosY = 0);

	/**
	 * Sets the name and color of a Named Reroute Declaration. Its usages show the new name and color, since they read
	 * both from the declaration. If another declaration in the asset already has Name, this one gets a numbered name,
	 * as in the editor. The material is not recompiled, because neither the name nor the color affects its shaders;
	 * set_editor_property on either one recompiles it.
	 * Raises if Declaration is null, has been deleted, or is not in a Material or MaterialFunction, or if Name is None.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API void UpdateNamedRerouteDeclaration(UMaterialExpressionNamedRerouteDeclaration* Declaration, FName Name, FLinearColor NodeColor);

	/**
	 * Adds a Named Reroute Usage node that outputs the value wired into Declaration, in the same asset and graph as the
	 * declaration. A usage made with CreateMaterialExpression has no declaration and fails to compile until it is bound
	 * with SetNamedRerouteDeclaration.
	 * Raises if Declaration is null, has been deleted, or is not in a Material or MaterialFunction.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API UMaterialExpressionNamedRerouteUsage* CreateNamedRerouteUsage(UMaterialExpressionNamedRerouteDeclaration* Declaration, int32 NodePosX = 0, int32 NodePosY = 0);

	/**
	 * Makes Usage read from Declaration instead of the declaration it had, if any. Other usages are not affected.
	 * Raises if either node is null, has been deleted, or is not in a Material or MaterialFunction, or if the two are in
	 * different assets.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API void SetNamedRerouteDeclaration(UMaterialExpressionNamedRerouteUsage* Usage, UMaterialExpressionNamedRerouteDeclaration* Declaration);

	/**
	 * Returns the declaration a Named Reroute Usage reads from, or None if it has none or its declaration has been
	 * deleted. Raises if Usage is null, has been deleted, or is not in a Material or MaterialFunction.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API UMaterialExpressionNamedRerouteDeclaration* GetNamedRerouteDeclaration(UMaterialExpressionNamedRerouteUsage* Usage);

	/**
	 * Returns every Named Reroute Usage that reads from Declaration, in any graph of its asset.
	 * Raises if Declaration is null, has been deleted, or is not in a Material or MaterialFunction.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API TArray<UMaterialExpressionNamedRerouteUsage*> GetNamedRerouteUsages(UMaterialExpressionNamedRerouteDeclaration* Declaration);

	/**
	 * Adds an input pin to a Custom node, after its existing inputs.
	 * Spaces are removed from InputName, since the name is used in the node's code.
	 * Wire the new pin with ConnectMaterialExpressions, by its name. A new Custom node already has one unnamed
	 * input, which its code can't read and which can't be removed.
	 * As with creating and connecting nodes, the material isn't recompiled (call RecompileMaterial, or
	 * UpdateMaterialFunction, once done), and an open Material Editor shows the new pin only after RefreshMaterialEditor
	 * or RefreshMaterialFunctionEditor, which drops edits made in the editor and not yet applied.
	 *
	 * @param	Custom		Custom node to add the input to
	 * @param	InputName	Name of the pin, and of the variable the node's code reads it as
	 * @return	Index of the new input in the node's Inputs
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API int32 AddCustomInput(UMaterialExpressionCustom* Custom, FName InputName);

	/**
	 * Adds an output pin to a Custom node, after its existing additional outputs.
	 * The node's code writes the output by assigning to a variable of
	 * that name. A node with additional outputs names its main output "return".
	 * As with AddCustomInput, the material isn't recompiled, and an open Material Editor shows the new pin only after
	 * RefreshMaterialEditor or RefreshMaterialFunctionEditor.
	 *
	 * @param	Custom		Custom node to add the output to
	 * @param	OutputName	Name of the pin, and of the variable the node's code assigns it to
	 * @param	OutputType	Type of the value the output carries
	 * @return	Index of the new output in the node's AdditionalOutputs. This is not its pin index: pin 0 is the main
	 *			output, and an additional output with no name, which the details panel can leave, has no pin.
	 */
	UFUNCTION(meta = (PythonCallable))
	static UE_API int32 AddCustomOutput(UMaterialExpressionCustom* Custom, FName OutputName, ECustomMaterialOutputType OutputType);

private:
	static void RecompileMaterialInternal(const TArray<UMaterial*>& Material, const FOnItemComplete* OnItemComplete);
	static void UpdateMaterialFunctionInternal(FMaterialUpdateContext& UpdateContext, UMaterialFunctionInterface* MaterialFunction, UMaterial* PreviewMaterial);
};

#undef UE_API
