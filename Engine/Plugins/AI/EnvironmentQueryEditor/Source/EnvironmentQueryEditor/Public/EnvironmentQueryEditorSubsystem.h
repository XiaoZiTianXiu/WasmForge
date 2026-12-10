// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "EnvironmentQuery/EnvQueryTypes.h"
#include "EnvironmentQueryEditorSubsystem.generated.h"

class UEnvironmentQueryGraphNode;
class UEnvQuery;

/**
 * Editor operations on Environment Query (EQS) assets for scripts. Options and tests are the query graph nodes the EQS editor
 * and the Environment Query toolset use.
 */
UCLASS(MinimalAPI)
class UEnvironmentQueryEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/**
	 * Returns the named parameters a query's generators and tests are bound to (name, type and default value), as the EQS
	 * testing pawn and the Run EQS Query task list them. Value is the default as a number: an Int default as its integer
	 * value, a Bool default as 1 or 0.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "AI|EQS")
	ENVIRONMENTQUERYEDITOR_API TArray<FAIDynamicParam> GetQueryParameters(UEnvQuery* Query) const;

	/**
	 * Duplicates an option with its generator and tests, as Duplicate does in the EQS editor: bound parameter names and settings
	 * hidden by an edit condition come across. Undoable.
	 * @param Option An option graph node.
	 * @param Index Where the copy goes among the query's options; -1 appends it.
	 * @return The new option graph node.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "AI|EQS")
	ENVIRONMENTQUERYEDITOR_API UEnvironmentQueryGraphNode* DuplicateOption(UEnvironmentQueryGraphNode* Option, int32 Index = -1);

	/**
	 * Copies a test into an option of the same or another query, as Copy and Paste do in the EQS editor. Undoable.
	 * @param Test A test graph node.
	 * @param TargetOption The option graph node that receives the copy.
	 * @param Index Where the copy goes among the option's tests; -1 appends it.
	 * @return The new test graph node.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "AI|EQS")
	ENVIRONMENTQUERYEDITOR_API UEnvironmentQueryGraphNode* CopyTest(UEnvironmentQueryGraphNode* Test, UEnvironmentQueryGraphNode* TargetOption, int32 Index = -1);
};
