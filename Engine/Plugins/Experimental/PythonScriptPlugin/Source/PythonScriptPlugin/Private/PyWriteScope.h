// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IncludePython.h"
#include "PyUtil.h"

#if WITH_PYTHON

class FPyWrapperOwnerContext;
struct FSoftObjectPath;

namespace PyUtil
{
	/**
	 * Decides whether one write to a property is allowed, and carries that decision across the conversion
	 * that performs it. It answers "is the property writable", "is the property visible to this write" and,
	 * while the conversion runs, "may this property hold this class or reference".
	 *
	 * The property gates run when the scope is created: the property flags always, and when
	 * Editor.Scripting.EnforceEditorPropertyAccess is set also the property editor's edit gates and
	 * allow-list. When enforced, the scope is also armed: every object, class, soft, weak and interface
	 * value converted on this thread while it is alive is checked against the global Class Viewer filter
	 * and the project's asset reference policy, with the owning object as the referencing asset. A refused
	 * value fails its conversion and records the reason here, so the creator reports it instead of a
	 * generic conversion error. Scopes nest; only armed ones are consulted, innermost first.
	 *
	 * Enforcement is decided by PyUtil::ShouldEnforceEditorPropertyAccess, which unreal.LegacyPropertyAccess turns off.
	 *
	 * This is a compatibility switch, not a security boundary: script can set the CVar or enter the scope.
	 */
	class FWriteScope
	{
	public:
		/** What an in-place container mutation does with the values script gives it. */
		enum class EContainerWrite : uint8
		{
			/** Removes, reorders or resizes elements; stores nothing converted from script, so values are not checked. */
			Modify,
			/** Also stores values converted from script, which are checked like a property assignment. */
			Store,
		};

		/**
		 * An assignment to InProp on the instance InOwnerData of InOwnerStruct. Always checks the property flags.
		 * @param InOwnerObject The object that owns the property, or null for struct data that has no owner.
		 */
		FWriteScope(const UStruct* InOwnerStruct, const void* InOwnerData, const FProperty* InProp, const UObject* InOwnerObject,
			const uint64 InReadOnlyFlags, const bool bInOwnerIsTemplate, const EPropertyWriteKind InWriteKind);

		/**
		 * An in-place mutation of the container that a container wrapper's owner context says belongs to a
		 * property. Checks nothing unless editor property access is enforced, nor for a container that has no
		 * owning property (one script created itself), since that is not a write to anything.
		 */
		FWriteScope(const FPyWrapperOwnerContext& InContainerOwner, const EContainerWrite InWrite);

		~FWriteScope();

		FWriteScope(const FWriteScope&) = delete;
		FWriteScope& operator=(const FWriteScope&) = delete;

		// Scopes must be locals, as armed scopes have to be destroyed in the reverse of the order they were armed
		static void* operator new(size_t) = delete;
		static void* operator new[](size_t) = delete;

		/** Whether the write was refused, either up front or by a value converted since. */
		bool IsDenied() const { return !Denial.IsEmpty(); }

		/** Why the write was refused, phrased to follow "Property 'X' ...". Empty if it was not. */
		const FString& GetDenial() const { return Denial; }

		/**
		 * If the write was refused, raises a Python exception naming the property and its owner, replacing any
		 * pending error, and returns true. If it was not, does nothing and returns false, leaving any pending error
		 * as it was, so this can follow any failure of a conversion. For a container wrapper InErrorContext is the wrapper.
		 */
		template <typename T>
		bool RaiseIfDenied(T* InErrorContext) const
		{
			if (!IsDenied())
			{
				return false;
			}
			SetPythonError(PyExc_Exception, InErrorContext, *GetContainerDenialMessage());
			return true;
		}

		/**
		 * True if no armed scope exists on this thread or Target may be referenced. Otherwise records the
		 * reason on the innermost armed scope. Called by the conversion of every reference value.
		 */
		static bool PassesChecks(const UObject* Target);

		/**
		 * As above, for a reference by path, which may be to something that is not loaded. Such a target is checked
		 * against the asset reference policy only, as the class filter needs the class loaded.
		 */
		static bool PassesChecks(const FSoftObjectPath& Target);

		/**
		 * As PassesChecks, for every reference held by Value, a value of Prop (including references held by structs and
		 * containers nested within it). For a value that is copied in as a whole, such as a wrapped struct or container,
		 * rather than converted one reference at a time. Check it before it is stored.
		 */
		static bool PassesValueChecks(const FProperty* Prop, const void* Value);

		/** As PassesValueChecks, for a value of the given struct. */
		static bool PassesStructChecks(const UStruct* Struct, const void* StructValue);

	private:
		void Arm();
		FString GetContainerDenialMessage() const;

		const FProperty* Property = nullptr;
		const UStruct* OwnerStruct = nullptr;
		const UObject* OwnerObject = nullptr;
		FString Denial;
		FWriteScope* Previous = nullptr;
		bool bArmed = false;
	};
}

/**
 * Opens an FWriteScope named SCOPE_NAME for an in-place mutation of the container behind a container
 * wrapper, and returns FAILURE_VALUE from the enclosing function if the write is refused. Use it right after
 * the wrapper's ValidateInternalState. Where a conversion in the function can fail, call
 * SCOPE_NAME.RaiseIfDenied(CONTAINER) after reporting its generic error: a value that was refused is then reported as
 * refused, and any other failure keeps the error that was reported.
 */
#define PYUTIL_BEGIN_CONTAINER_WRITE(SCOPE_NAME, CONTAINER, WRITE, FAILURE_VALUE)	\
	PyUtil::FWriteScope SCOPE_NAME((CONTAINER)->OwnerContext, (WRITE));				\
	if (SCOPE_NAME.RaiseIfDenied(CONTAINER))										\
	{																				\
		return FAILURE_VALUE;														\
	}

#endif	// WITH_PYTHON
