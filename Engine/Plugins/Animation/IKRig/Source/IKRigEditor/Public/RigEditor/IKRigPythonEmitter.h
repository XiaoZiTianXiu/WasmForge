// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"

#include "IKRigPythonEmitter.generated.h"

#define UE_API IKRIGEDITOR_API

class UIKRetargeter;
class UIKRigDefinition;

/**
 * Generates Python scripts that rebuild an IK Rig or an IK Retargeter through the script API (the IK Rig and IK Retargeter controllers, their
 * solver and op controllers, and set_editor_property for the asset's editable properties), and compares two assets property by property.
 * Generating a script, running it and comparing the new asset with the original finds the settings the script API cannot set.
 *
 * A generated script starts with "import unreal", raises before it creates anything if an asset of the given name is already in the given folder,
 * creates the new asset there (the variable ik_rig or retargeter holds it), and refers to the other assets it needs (preview meshes, IK Rigs) by
 * their object paths. Each setting the script API cannot set is a comment line that starts with "# Not settable through the script API: " and
 * names it; the Get...UnsettableFields functions list the same settings. Names in the paths are Python string literals, as in Profiles['Name'].
 *
 * The comparisons walk the reflected properties of both assets, through structs, arrays, maps, sets, instanced structs (solvers, ops), property
 * bags (variables) and the objects the asset owns (goals). They ignore what is expected to differ between an asset and its rebuilt copy:
 * transient properties (the controller, the version counter and other runtime or editor caches, which are not saved), deprecated properties (data
 * from older versions, converted when the asset loads), FGuid values (identifiers made when an item is created), the IK Rig skeleton's working
 * state (the current pose and the mesh it was last initialized with), and the names of the objects the asset owns (goals are compared by their
 * properties, in order). Floating point values are equal when they differ by no more than 1e-5 relative to the larger of the two, or by no more
 * than 1e-8 (for values near zero): a pose computed again from the mesh, or a quaternion normalized again, differs in the last digits; an infinity
 * or NaN is only equal to the same value. Arrays of per-chain settings in the assets' ops are matched by target chain name, since the ops keep them
 * in the order of their IK Rig's chains, which is not a setting; the generated scripts give them in that order, matching names without regard to
 * case, as the engine does. In Stride Warp and Speed Plant, whose entries are made from their parent op's chains, a chain with no entry and a
 * chain whose entry is turned off (EnableStrideWarping false, or Alpha 0) are equal, since neither is run; the generated scripts add the entries
 * an asset lacks turned off. Override sets are compared by their place among the sets under the same parent, which is what the editor shows, not
 * by their display order values. How large the editor draws bones (BoneSize, BoneDrawSize) is a display preference: the scripts leave it and the
 * comparisons ignore it.
 */
UCLASS(MinimalAPI, BlueprintType)
class UIKRigPythonEmitter : public UObject
{
	GENERATED_BODY()

public:

	/** Generate a Python script that creates a new IK Rig and rebuilds InIKRig into it through the IK Rig controller and its solver controllers:
	 * preview mesh, excluded bones, retarget root and root motion bone, goals and their settings, solvers (type, start and end bone, connected goals,
	 * settings, goal settings and bone settings, enabled), retarget chains, and the asset's other editable properties that differ from their defaults.
	 * Raises a script error, and returns no lines, if InIKRig is None, or InPackagePath and InAssetName do not name a valid package in a mounted
	 * content folder.
	 * @param InIKRig the IK Rig to rebuild
	 * @param InPackagePath the folder the script creates the new IK Rig in, for example "/Game/Rebuilt"
	 * @param InAssetName the name of the new IK Rig; the script raises if an asset of that name is already in the folder
	 * @return the lines of the script */
	UFUNCTION(meta = (PythonCallable), Category = "IK Rig")
	UE_EXPERIMENTAL(5.9, "Generating Python scripts that rebuild IK Rigs and IK Retargeters is experimental and may change.")
	static UE_API TArray<FString> GenerateIKRigPythonCommands(const UIKRigDefinition* InIKRig, const FString& InPackagePath, const FString& InAssetName);

	/** List the settings of InIKRig that the script GenerateIKRigPythonCommands makes cannot set, each as "<property path>: <reason>" (the same
	 * settings the script names in comments). Empty if the script sets everything it knows of.
	 * Raises a script error, and returns nothing, if InIKRig is None.
	 * @param InIKRig the IK Rig to check
	 * @return a line for each setting that cannot be set */
	UFUNCTION(meta = (PythonCallable), Category = "IK Rig")
	UE_EXPERIMENTAL(5.9, "Generating Python scripts that rebuild IK Rigs and IK Retargeters is experimental and may change.")
	static UE_API TArray<FString> GetIKRigUnsettableFields(const UIKRigDefinition* InIKRig);

	/** Generate a Python script that creates a new IK Retargeter and rebuilds InRetargeter into it through the IK Retargeter controller and its op
	 * controllers: source and target IK Rigs and preview meshes, the asset's other editable properties that differ from their defaults, retarget poses
	 * (root offset and bone rotation offsets) and the current poses, the op stack in order (type, name, parent, IK Rig and settings), the chain
	 * mapping of each op, variables (type and default value) and override sets (parent, active by default, property overrides, their values and
	 * bindings). Retarget profiles stored on the asset, and the container type and default value of a variable that holds an array, set or map,
	 * cannot be set from a script and are named in comments.
	 * Raises a script error, and returns no lines, if InRetargeter is None, or InPackagePath and InAssetName do not name a valid package in a
	 * mounted content folder.
	 * @param InRetargeter the IK Retargeter to rebuild
	 * @param InPackagePath the folder the script creates the new IK Retargeter in, for example "/Game/Rebuilt"
	 * @param InAssetName the name of the new IK Retargeter; the script raises if an asset of that name is already in the folder
	 * @return the lines of the script */
	UFUNCTION(meta = (PythonCallable), Category = "IK Retarget")
	UE_EXPERIMENTAL(5.9, "Generating Python scripts that rebuild IK Rigs and IK Retargeters is experimental and may change.")
	static UE_API TArray<FString> GenerateRetargeterPythonCommands(const UIKRetargeter* InRetargeter, const FString& InPackagePath, const FString& InAssetName);

	/** List the settings of InRetargeter that the script GenerateRetargeterPythonCommands makes cannot set, each as "<property path>: <reason>"
	 * (the same settings the script names in comments). Empty if the script sets everything it knows of.
	 * Raises a script error, and returns nothing, if InRetargeter is None.
	 * @param InRetargeter the IK Retargeter to check
	 * @return a line for each setting that cannot be set */
	UFUNCTION(meta = (PythonCallable), Category = "IK Retarget")
	UE_EXPERIMENTAL(5.9, "Generating Python scripts that rebuild IK Rigs and IK Retargeters is experimental and may change.")
	static UE_API TArray<FString> GetRetargeterUnsettableFields(const UIKRetargeter* InRetargeter);

	/** Compare two IK Rigs property by property (skeleton, goals, solvers with their settings, retarget definition and the other properties), and
	 * list each difference as "<property path>: <value in InIKRig> | <value in InOtherIKRig>". See the class comment for what is ignored.
	 * Raises a script error, and returns nothing, if either IK Rig is None.
	 * @param InIKRig an IK Rig, for example the original
	 * @param InOtherIKRig the IK Rig to compare it with, for example the one a generated script made
	 * @return the differences; empty if the IK Rigs are equal */
	UFUNCTION(meta = (PythonCallable), Category = "IK Rig")
	UE_EXPERIMENTAL(5.9, "Generating Python scripts that rebuild IK Rigs and IK Retargeters is experimental and may change.")
	static UE_API TArray<FString> CompareIKRigs(const UIKRigDefinition* InIKRig, const UIKRigDefinition* InOtherIKRig);

	/** Compare two IK Retargeters property by property (IK Rigs, preview meshes, retarget poses, ops with their settings, profiles, override sets,
	 * variables and the other properties), and list each difference as "<property path>: <value in InRetargeter> | <value in InOtherRetargeter>".
	 * See the class comment for what is ignored.
	 * Raises a script error, and returns nothing, if either IK Retargeter is None.
	 * @param InRetargeter an IK Retargeter, for example the original
	 * @param InOtherRetargeter the IK Retargeter to compare it with, for example the one a generated script made
	 * @return the differences; empty if the IK Retargeters are equal */
	UFUNCTION(meta = (PythonCallable), Category = "IK Retarget")
	UE_EXPERIMENTAL(5.9, "Generating Python scripts that rebuild IK Rigs and IK Retargeters is experimental and may change.")
	static UE_API TArray<FString> CompareRetargeters(const UIKRetargeter* InRetargeter, const UIKRetargeter* InOtherRetargeter);
};

#undef UE_API
