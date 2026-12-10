// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UObject/StructOnScope.h"

class ADisplayClusterRootActor;
class FAutomationTestBase;
class UDisplayClusterBlueprint;
class UFunction;
class UWorld;

/**
 * Helpers shared by the DisplayCluster.Script.* specs (Private/Script/<Area>.spec.cpp).
 */
namespace DisplayClusterScriptTestUtils
{
	/**
	 * Creates a transient config asset under a unique /Temp name with NumNodes nodes named Node_0, Node_1, ... and
	 * ViewportsPerNode viewports per node named VP_0, VP_1, ... (numbered across the cluster). Node_0 is the primary node.
	 * Nothing is transacted. Clean up with DisplayClusterTestUtils::CleanUpAssetAndPackage.
	 */
	UDisplayClusterBlueprint* CreateTestConfigAsset(int32 NumNodes, int32 ViewportsPerNode);

	/** Spawns a stage (root actor) of the asset into World, e.g. DisplayClusterTestUtils::CreateWorld(). Null on failure. */
	ADisplayClusterRootActor* PlaceTestStage(UWorld* World, UDisplayClusterBlueprint* Blueprint);

	/**
	 * The parameter block of a UFunction, filled by name, for CallAndCaptureScriptError. The return value is the
	 * parameter named "ReturnValue".
	 */
	class FScriptCallParams
	{
	public:
		FScriptCallParams(UObject* InTarget, FName InFunctionName);

		FScriptCallParams(const FScriptCallParams&) = delete;
		FScriptCallParams& operator=(const FScriptCallParams&) = delete;

		/** Null if the target is null or has no such function (an error is logged). */
		UFunction* GetFunction() const { return Function; }
		UObject* GetTarget() const { return Target; }
		void* GetData() { return Params.GetStructMemory(); }

		/** Pointer to a parameter, or null (with an error logged) if it doesn't exist or its size doesn't match T. */
		template <typename T>
		T* Find(FName ParamName)
		{
			return static_cast<T*>(FindParam(ParamName, sizeof(T)));
		}

		/** Sets a parameter; logs an error if it doesn't exist. */
		template <typename T>
		void Set(FName ParamName, const T& Value)
		{
			if (T* Param = Find<T>(ParamName))
			{
				*Param = Value;
			}
		}

	private:
		void* FindParam(FName ParamName, int32 ExpectedSize);

		UObject* Target = nullptr;
		UFunction* Function = nullptr;
		FStructOnScope Params;
	};

	/**
	 * Calls Target's UFunction named Function through ProcessEvent, so a script frame exists and RaiseScriptError fires
	 * as it does for Python. Params is the function's parameter block (see FScriptCallParams) or null for a function
	 * without parameters. Returns whether the call raised a script error; OutError receives its message (empty if not).
	 * The LogScript warning that each raise also prints is suppressed during the call. An unknown function is logged as
	 * an error (failing the running test) and returns false.
	 */
	bool CallAndCaptureScriptError(UObject* Target, FName Function, void* Params, FString& OutError);

	/** CallAndCaptureScriptError with the target, function and parameters of InOutParams (outputs are written back to it). */
	bool CallAndCaptureScriptError(FScriptCallParams& InOutParams, FString& OutError);

	/** Undo history length, excluding undone (redo) entries that the next transaction discards. */
	int32 GetNumUndoableTransactions();

	/**
	 * Checks that Mutate records exactly one undo transaction that undo and redo fully revert and reapply:
	 * 1. records a sentinel transaction (so redo entries left by earlier steps don't skew the count);
	 * 2. runs Mutate, asserts exactly one new transaction, and runs CheckAfter;
	 * 3. undoes and runs CheckBefore;
	 * 4. redoes and runs CheckAfter.
	 * The checks report through Test. Stops after step 2 if the transaction count is wrong.
	 */
	void ExpectUndoRedo(FAutomationTestBase& Test, TFunction<void()> Mutate, TFunction<void()> CheckBefore, TFunction<void()> CheckAfter);

	/**
	 * Whether the last undoable transaction records Expected, and Expected is a non-template config object
	 * (UDisplayClusterConfigurationData_Base), actor or actor component. This is the Multi-User replication proxy: the
	 * nDisplay Multi-User filter (DisplayClusterMultiUserManager.cpp) force-includes non-template config objects, and
	 * Concert's defaults include actors and components. It doesn't check RF_Transient, because test worlds are transient.
	 */
	bool LastTransactionContainsNonTemplateConfigObject(UObject* Expected);

	/**
	 * Clears the editor's undo history. Call it after a test whose transactions reference test objects, so a later
	 * undo can't reach objects the test destroyed.
	 */
	void ResetTransactions();

	/**
	 * Evaluates one Python expression in the editor's Python and returns its repr in OutResult. Python errors are logged
	 * by the Python plugin (failing the running test). bOutPythonAvailable is false (and the function returns false)
	 * when Python isn't loaded or initialized; skip the check with a warning then.
	 */
	bool EvaluatePython(const FString& Expression, FString& OutResult, bool& bOutPythonAvailable);
}

#endif
