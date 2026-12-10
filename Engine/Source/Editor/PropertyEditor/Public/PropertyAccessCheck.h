// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "UObject/PropertyAccessUtil.h"

class FProperty;
struct FSoftObjectPath;
class UClass;
class UObject;
class UStruct;

namespace UE::PropertyEditor
{
	/** Which gate (if any) rejected a property access (set or get). */
	enum class EPropertyAccessDenial : uint8
	{
		Allowed,
		ReadOnly,
		CannotEditTemplate,
		CannotEditInstance,
		AccessProtected,
		/** The property-flags gate denied with a bit combination this enum does not name. */
		UndecodedFlags,
		CannotEditChange,
		DisabledByEditCondition,
		PermissionListFiltered,
	};

	/** Structured outcome of CheckCanSetProperty / CheckCanGetProperty. Callers format their own user-facing message. */
	struct FPropertyAccessResult
	{
		EPropertyAccessDenial Denial = EPropertyAccessDenial::Allowed;
		/** Flags from the property-flags gate, when that gate ran. */
		EPropertyAccessResultFlags AccessFlags = EPropertyAccessResultFlags::Success;
		/** Extra context for the reason, e.g. the EditCondition expression. */
		FString Detail;

		bool IsAllowed() const { return Denial == EPropertyAccessDenial::Allowed; }
	};

	/**
	 * Inputs for the check. Supply as much context as you have: each gate runs only when its inputs are
	 * present, so a sparser context yields a weaker check rather than an error.
	 */
	struct FCanSetPropertyContext
	{
		const FProperty* Property = nullptr;
		const UStruct* OwnerStruct = nullptr;
		/** Value memory matching OwnerStruct - an object pointer or struct data. */
		const void* ContainerMemory = nullptr;
		const UObject* OwnerObject = nullptr;
		uint64 ReadOnlyFlags = PropertyAccessUtil::EditorReadOnlyFlags;
		/** Overrides the template/instance state that would otherwise be derived from OwnerObject. */
		TOptional<bool> OwnerIsTemplateOverride;
		/** Skips the property-flags gate (and so ReadOnlyFlags and OwnerIsTemplateOverride), for callers that expose the property by other means. The edit gates still run. */
		bool bIgnorePropertyFlags = false;
	};

	/** Decides whether Property may be set, layering the property editor's own edit gates over the property flags. */
	PROPERTYEDITOR_API FPropertyAccessResult CheckCanSetProperty(const FCanSetPropertyContext& Context);

	/** Convenience overload for a live object, which supplies the whole context. */
	PROPERTYEDITOR_API FPropertyAccessResult CheckCanSetProperty(
		const UObject* OwnerObject, const FProperty* Property,
		uint64 ReadOnlyFlags = PropertyAccessUtil::EditorReadOnlyFlags);

	/**
	 * Deleted: a type object is not an instance. Without this, a UStruct* would bind to the overload
	 * above (UStruct is-a UObject) and be checked as the object being written. Pass struct data through
	 * FCanSetPropertyContext instead.
	 */
	FPropertyAccessResult CheckCanSetProperty(
		const UStruct* OwnerStruct, const FProperty* Property,
		uint64 ReadOnlyFlags = PropertyAccessUtil::EditorReadOnlyFlags) = delete;

	/**
	 * Decides whether Property may be read. Reads are subject to a subset of the set path's gates.
	 * Takes the struct that OWNS the property: because UStruct is-a UObject, a UClass* or UScriptStruct*
	 * binds here rather than to the object overload below, so pass a UObject* only to name an instance.
	 * bIgnorePropertyFlags skips the property-flags gate, for callers that expose the property by other means.
	 */
	PROPERTYEDITOR_API FPropertyAccessResult CheckCanGetProperty(const UStruct* OwnerStruct, const FProperty* Property, bool bIgnorePropertyFlags = false);

	/** Convenience overload for a live object, which supplies its class as the owning struct. */
	PROPERTYEDITOR_API FPropertyAccessResult CheckCanGetProperty(const UObject* OwnerObject, const FProperty* Property);

	/**
	 * Whether Class passes the global Class Viewer filter, the same one the editor's class pickers consult.
	 * Permissive when no filter is registered; an invalid Class is never allowed. Like the CheckCan*Property
	 * functions this never consults the CVar below; callers do.
	 */
	PROPERTYEDITOR_API bool IsClassAllowed(const UClass* Class);

	/**
	 * Whether the project's asset reference policy lets Referencer reference Target, which need not be loaded.
	 * Permissive when there is no policy, or nothing is known about Referencer or Target. Like the
	 * CheckCan*Property functions this never consults the CVar below; callers do.
	 */
	PROPERTYEDITOR_API bool CanReferenceAsset(const UObject* Referencer, const FSoftObjectPath& Target);

	/**
	 * Whether editor-scripting entry points should enforce the property editor's edit gates on top of the
	 * property flags, per the `Editor.Scripting.EnforceEditorPropertyAccess` CVar. This is a compatibility
	 * switch for callers that historically checked flags only, NOT a security boundary - script can set
	 * the CVar. The CheckCan*Property functions never consult it; callers do.
	 */
	PROPERTYEDITOR_API bool ShouldEnforceEditorPropertyAccess();
}
