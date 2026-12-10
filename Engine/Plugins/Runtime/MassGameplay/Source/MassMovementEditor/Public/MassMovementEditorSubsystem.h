// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "EditorSubsystem.h"
#include "MassMovementTypes.h"
#include "UObject/NameTypes.h"

#include "MassMovementEditorSubsystem.generated.h"

#define UE_API MASSMOVEMENTEDITOR_API

/**
 * Editor scripting for Mass movement styles (Project Settings > Engine > Mass > Mass Movement), for what the
 * movement style list and the style picker do. Python only.
 */
UCLASS(MinimalAPI)
class UMassMovementEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/** @return The names of the movement styles the project defines, in order, as the style picker lists them. */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|Movement")
	UE_API TArray<FName> GetMovementStyleNames() const;

	/**
	 * Returns a reference to the named movement style, with its name and ID, as picking it in a style picker sets them.
	 * Assign it to a movement style property, e.g. a Movement trait's movement style parameters.
	 * @param StyleName A movement style the project defines, by a name no other style uses.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|Movement")
	UE_API FMassMovementStyleRef MakeMovementStyleRef(FName StyleName) const;

	/**
	 * @return The name of the movement style a reference points at, found by its ID as the style picker finds it;
	 *   None when the ID is unset or matches no style (the picker shows "Invalid Style").
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|Movement")
	UE_API FName GetMovementStyleName(const FMassMovementStyleRef& StyleRef) const;

	/**
	 * Adds a movement style with a new ID, as adding an entry to the movement style list does. Undoable.
	 * Call SaveMovementStyles to write the list to the project's config.
	 * @param StyleName A name no other style uses.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|Movement")
	UE_API void AddMovementStyle(FName StyleName);

	/**
	 * Removes a movement style. References to it no longer resolve. Undoable.
	 * Call SaveMovementStyles to write the list to the project's config.
	 * @param StyleName A movement style the project defines, by a name no other style uses.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|Movement")
	UE_API void RemoveMovementStyle(FName StyleName);

	/** Writes the movement style list to the project's default Mass config (DefaultMass.ini). */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|Movement")
	UE_API void SaveMovementStyles();
};

#undef UE_API
