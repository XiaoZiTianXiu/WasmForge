// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "EditorSubsystem.h"
#include "MassLookAtTypes.h"
#include "UObject/NameTypes.h"

#include "MassAIBehaviorEditorSubsystem.generated.h"

/**
 * Editor scripting for Mass AI behavior settings, for what their Details panel pickers do. Python only.
 */
UCLASS()
class UMassAIBehaviorEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/**
	 * @return The names of the look-at priorities the project defines (Project Settings > Plugins > Mass LookAt),
	 *   as the priority dropdown lists them.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|LookAt")
	TArray<FName> GetLookAtPriorityNames() const;

	/**
	 * Returns the look-at priority with the given name, as picking it in the priority dropdown sets it. Assign it to a
	 * look-at priority property, e.g. a Look At Target trait's priority.
	 * @param PriorityName A look-at priority the project defines, by a name no other priority uses.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|LookAt")
	FMassLookAtPriority MakeLookAtPriority(FName PriorityName) const;

	/**
	 * @return The name of a look-at priority as the priority dropdown shows it; None when the priority is unset or the
	 *   project defines no name for it.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|LookAt")
	FName GetLookAtPriorityName(const FMassLookAtPriority& Priority) const;
};
