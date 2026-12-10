// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"

#include "MassEntityConfigEditorSubsystem.generated.h"

#define UE_API MASSGAMEPLAYEDITOR_API

class UMassEntityTraitBase;
class UScriptStruct;

/**
 * Editor scripting for Mass entity config traits, for what their Details panel pickers do.
 * Python only. The Assorted Fragments trait's fragments and tags are picked by struct type, as its
 * pickers offer them; fragment values are read and written in the struct's text form, e.g. "(Radius=77.0)",
 * since Mass fragment structs are not exported to Python.
 */
UCLASS(MinimalAPI)
class UMassEntityConfigEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/**
	 * Adds a fragment of FragmentType to an Assorted Fragments trait, as picking it in the trait's Fragments list does. Undoable.
	 * @param Trait An Assorted Fragments trait.
	 * @param FragmentType A fragment struct (a child of FMassFragment), e.g. unreal.load_object(None, "/Script/MassCommon.AgentRadiusFragment").
	 * @param ValuesText The fragment's values in the struct's text form, e.g. "(Radius=77.0)"; empty for the defaults.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|Entity Config")
	UE_API void AddAssortedFragment(UMassEntityTraitBase* Trait, UScriptStruct* FragmentType, const FString& ValuesText);

	/**
	 * Adds a tag of TagType to an Assorted Fragments trait, as picking it in the trait's Tags list does. Undoable.
	 * @param Trait An Assorted Fragments trait.
	 * @param TagType A tag struct (a child of FMassTag).
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|Entity Config")
	UE_API void AddAssortedTag(UMassEntityTraitBase* Trait, UScriptStruct* TagType);

	/**
	 * Removes the fragment or tag of Type from an Assorted Fragments trait. Undoable.
	 * @param Trait An Assorted Fragments trait.
	 * @param Type The fragment or tag struct to remove.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|Entity Config")
	UE_API void RemoveAssortedElement(UMassEntityTraitBase* Trait, UScriptStruct* Type);

	/** @return The fragment structs an Assorted Fragments trait adds, in order. */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|Entity Config")
	UE_API TArray<UScriptStruct*> GetAssortedFragmentTypes(UMassEntityTraitBase* Trait) const;

	/** @return The tag structs an Assorted Fragments trait adds, in order. */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|Entity Config")
	UE_API TArray<UScriptStruct*> GetAssortedTagTypes(UMassEntityTraitBase* Trait) const;

	/**
	 * @param Trait An Assorted Fragments trait.
	 * @param FragmentType A fragment struct the trait adds.
	 * @return The fragment's values in the struct's text form, e.g. "(Radius=77.000000)".
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|Entity Config")
	UE_API FString GetAssortedFragmentText(UMassEntityTraitBase* Trait, UScriptStruct* FragmentType) const;

	/**
	 * Sets an Assorted Fragments trait's fragment values from the struct's text form. Fields the text leaves out
	 * keep their values, except inside a nested instanced struct, which the text sets whole. Undoable.
	 * @param Trait An Assorted Fragments trait.
	 * @param FragmentType A fragment struct the trait adds.
	 * @param ValuesText The values, e.g. "(Radius=77.0)".
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Mass|Entity Config")
	UE_API void SetAssortedFragmentText(UMassEntityTraitBase* Trait, UScriptStruct* FragmentType, const FString& ValuesText);
};

#undef UE_API
