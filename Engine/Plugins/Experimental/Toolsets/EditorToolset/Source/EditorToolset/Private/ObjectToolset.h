// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "ObjectToolset.generated.h"

/**
 * Inspects and modifies the properties of Unreal Objects and Classes, including those defined by
 * Blueprints, and discovers classes and subclasses.
 */
UCLASS(BlueprintType, MinimalAPI)
class UObjectToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Finds all subclasses of a given class.
	 * @param BaseClass The class to search subclasses of.
	 * @param ClassName Optional case-insensitive substring filter on the class path.
	 * @return The subclasses matching the filter.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ObjectToolset")
	static TArray<FSoftClassPath> SearchSubclasses(UClass* BaseClass, const FString& ClassName = TEXT(""));

	/**
	 * Returns the class of an Unreal object, resolving a Blueprint to its generated class and
	 * returning a class unchanged.
	 * @param Instance The object instance to query.
	 * @return The class of the object.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ObjectToolset")
	static UClass* GetClass(UObject* Instance);

	/**
	 * Returns the property names on an object as dotted paths relative to Root, one element per property MaxDepth reaches,
	 * parents before children, without types or descriptions (GetPropertySchema has those). A struct cut by MaxDepth ends
	 * in " {...}". A container's bracket reports its live occupancy: "[0..2]" for array indices, ["Alpha", "Beta"] for map
	 * keys, a bare count for a set (never indexable), "[]" when empty, and "[?]" below an unsubscripted container, where no
	 * instance reaches. Narrow a range or key list to one entry before passing a path to GetProperties or SetProperties.
	 *
	 * An object reference is a leaf: to list the object it points at, such as a component, pass that object as Instance.
	 *
	 * @param Instance The object to query.
	 * @param Root Dotted path to list from. Empty lists the object itself. Subscript a container segment to list one element
	 *        with its real occupancy; without a subscript it lists the element type, so everything below reports "[?]".
	 * @param NameFilter Regular expression searched, ignoring case, in a property's name and its Keywords metadata. A match
	 *        lists with its subtree, a non-matching ancestor survives only as the prefix of its path. Only properties
	 *        MaxDepth reaches are searched, so pass MaxDepth 0 to search every level. Empty applies no filter.
	 * @param MaxDepth Levels below Root to expand. Zero or less expands every level. Defaults to one here so an agent cannot
	 *        dump a whole object tree by accident.
	 * @return The paths, empty when nothing matches NameFilter.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ObjectToolset")
	static TArray<FString> ListProperties(UObject* Instance, const FString& Root = TEXT(""), const FString& NameFilter = TEXT(""),
		int32 MaxDepth = 1);

	/**
	 * Returns a JSON Schema of the properties on an object, with each property's type and description. Much larger
	 * than ListProperties, so find the property there and come here only when its type is needed.
	 *
	 * A schema describes types rather than an instance, so Root cannot carry a subscript.
	 *
	 * @param Instance The object to query.
	 * @param Root Dotted path to describe from. Empty describes the object itself. A container segment describes its
	 *        element type.
	 * @param MaxDepth Levels below Root to describe. Zero or less describes every level. Defaults to one here so an
	 *        agent cannot dump a whole schema by accident.
	 * @return The JSON Schema "properties" object describing Root's children.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ObjectToolset")
	static FString GetPropertySchema(UObject* Instance, const FString& Root = TEXT(""), int32 MaxDepth = 1);

	/**
	 * Returns the values of one or more properties on an object.
	 * @param Instance The object to query.
	 * @param Properties The names or dotted paths of the properties to query, such as
	 *        "BodyInstance.MassInKgOverride" or "OverrideMaterials[0]". Results are keyed by the
	 *        path as written.
	 * @return A JSON formatted string of the properties and their values.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ObjectToolset")
	static FString GetProperties(UObject* Instance, const TArray<FName>& Properties);

	/**
	 * Sets the values of properties on an object.
	 * @param Instance The object with the property.
	 * @param Values A JSON formatted string of the properties to set and their values. Keys may
	 *        be names or dotted paths, such as {"BodyInstance.MassInKgOverride": 2.0} or
	 *        {"OverrideMaterials[0]": ...}. A subscript addresses an existing element; set the
	 *        whole container to add or remove elements. For an instanced sub-object property
	 *        that already has a value, its fields can be set directly with no extra wrapping. To
	 *        point it at a different existing object or a new instance of another class instead,
	 *        wrap the fields as {"refPath": ..., <fields>} naming that object's path or a class.
	 *        Set refPath to null and omit properties to clear it. A number or text outside the bounds
	 *        its own schema advertises (minimum, maximum, maxLength) is refused.
	 * @param bOverrideUnchangedValues Pass true so the instance keeps every value written, even one equal to the prefab's,
	 *        when the prefab later changes it. A bare {"refPath": ...} keeps the whole sub-object this way, listing its fields
	 *        keeps only those. Not kept: a sub-object nested in a struct, and an instanced array's existing elements when the
	 *        write adds or removes elements (write the array again for those).
	 * @return True if the property was set. False otherwise.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "ObjectToolset")
	static bool SetProperties(UObject* Instance, const FString& Values, bool bOverrideUnchangedValues = false);

	/**
	 * Resets properties on an object to the values of its template: the parent Blueprint's defaults for a Blueprint, the
	 * prefab's for an object a prefab instance inherited. An override recorded on a prefab instance's property is cleared
	 * with it, so the property follows the prefab again.
	 * @param Instance The object with the properties to reset.
	 * @param Properties The names or dotted paths of the properties to reset. On an object that tracks overrides such as
	 *        a prefab instance, a container is reset whole, so a subscript is refused, and a property whose override is
	 *        recorded on a property above it is reset by naming that property.
	 * @return True if all properties were reset. False otherwise.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "ObjectToolset")
	static bool ResetProperties(UObject* Instance, const TArray<FName>& Properties);

private:
	/** Returns the CDO when Instance is a Blueprint, otherwise returns Instance unchanged. */
	static UObject* GetInstanceObject(UObject* Instance);
	/** Returns the object Instance's properties live on when it may be written, otherwise null after raising why. */
	static UObject* RequireEditableInstance(UObject* Instance);

	/**
	 * Returns whether a write to Object is allowed, raising if Object is class default data that a
	 * Blueprint does not own.
	 *
	 * Writing a CDO or archetype is how Blueprint defaults are edited, so a Blueprint's CDO and the
	 * component templates and default subobjects under it are allowed. Every other class's defaults
	 * (native, Python or Verse) change every object of that class created afterwards and cannot be
	 * saved with the project, so they are refused. Config-backed settings objects are CDOs as well,
	 * but they go through ConfigSettingsToolset, which does not call this.
	 */
	static bool RequireBlueprintOwnedTemplate(const UObject* Object);

	friend class FObjectToolsetSpec;
};
