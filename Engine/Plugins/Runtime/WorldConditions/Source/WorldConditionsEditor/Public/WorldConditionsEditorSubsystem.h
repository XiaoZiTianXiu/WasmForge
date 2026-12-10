// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "WorldConditionsEditorSubsystem.generated.h"

#define UE_API WORLDCONDITIONSEDITOR_API

/**
 * Editor operations on the World Condition queries an object holds (in its properties, arrays, instanced structs and instanced
 * sub-objects), for scripts. The details panel keeps a query compiled while it is edited; a script edit does not, until these run.
 */
UCLASS(MinimalAPI)
class UWorldConditionsEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/**
	 * Recompiles every World Condition query held by the object from its editable conditions, as the details panel does after each
	 * edit. A query edited from script keeps its previous compiled form until this runs (or the asset is saved and loaded).
	 * A Smart Object definition recompiles its own queries when they are edited. Queries are found in properties, arrays, nested and
	 * instanced structs, instanced subobjects and data table rows, not in maps or sets.
	 * @return the number of queries found, including any that failed to compile (ValidateQueries says why).
	 */
	UFUNCTION(Category = "World Conditions", meta = (PythonCallable, ScriptName = "InitializeQueries"))
	UE_API int32 InitializeQueries(UObject* Owner) const;

	/**
	 * Lists the problems in the World Condition queries held by the object that the editor's pickers prevent but a script edit can
	 * produce: a query with conditions and no schema, empty conditions, expression depths past the deepest the picker offers, more
	 * conditions than the runtime supports, condition types the schema does not allow, and set context data references naming data
	 * the schema does not define. Queries are found as for InitializeQueries.
	 * @return one line per problem, prefixed with the property path of its query; empty when there is none.
	 */
	UFUNCTION(Category = "World Conditions", meta = (PythonCallable, ScriptName = "ValidateQueries"))
	UE_API TArray<FString> ValidateQueries(UObject* Owner) const;
};

#undef UE_API
