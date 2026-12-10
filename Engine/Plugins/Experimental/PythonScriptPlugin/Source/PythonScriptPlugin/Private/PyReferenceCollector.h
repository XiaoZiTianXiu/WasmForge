// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IncludePython.h"
#include "UObject/GCObject.h"
#include "UObject/ScriptDelegateFwd.h"
#include "UObject/WeakObjectPtr.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Templates/Function.h"

#if WITH_PYTHON

struct FPyWrapperBase;

/**
 * What FPyReferenceCollector::FlagUnrealGeneratedTypesForPurge flagged, waiting for the garbage collection that
 * CollectPurgedUnrealGeneratedTypes runs. Handed back to the caller rather than kept on the collector so that a purge
 * nested inside another (an unload started from Python while one is under way) cannot see or clobber the outer one.
 */
struct FPyPendingTypePurge
{
	/** Whether anything at all was flagged; the collection is only worth its cost when this is set */
	bool bHasObjectsToPurge = false;

	/** The flagged objects other than class default objects; whichever survive the collection are reported and stripped of their Python resources */
	TArray<FWeakObjectPtr> FlaggedObjects;
};

enum class EPyReferenceCollectorFlags : uint8
{
	None = 0,
	IncludeObjects = 1<<0,
	IncludeInterfaces = 1<<1,
	IncludeStructs = 1<<2,
	IncludeDelegates = 1<<3,
	IncludeArrays = 1<<4,
	IncludeSets = 1<<5,
	IncludeMaps = 1<<6,
	IncludeContainers = IncludeArrays | IncludeSets | IncludeMaps,
	IncludeAll = IncludeObjects | IncludeInterfaces | IncludeStructs | IncludeDelegates | IncludeContainers,
};
ENUM_CLASS_FLAGS(EPyReferenceCollectorFlags)

/** Singleton instance that keeps UObject instances alive while they're being referenced by Python */
class FPyReferenceCollector : public FGCObject
{
public:
	/** Access the singleton instance */
	static FPyReferenceCollector& Get();

	/** Add a wrapped instance so it can be reference collected */
	void AddWrappedInstance(FPyWrapperBase* InInstance);

	/** Remove a wrapped instance */
	void RemoveWrappedInstance(FPyWrapperBase* InInstance);

	/** Move every wrapper still using a replaced type onto its new type */
	void RetypeWrappedObjectInstances(PyTypeObject* InOldType, PyTypeObject* InNewType);

	/** Purge any Python references to the objects (and their inner objects) of every wrapper using exactly the given type (eg, because its class is being deleted) */
	void PurgeWrappedObjectInstancesOfType(PyTypeObject* InType);

	/** Call InFunc for every wrapper whose Python type is exactly InType */
	void ForEachWrappedInstanceOfType(PyTypeObject* InType, TFunctionRef<void(FPyWrapperBase*)> InFunc);

	/** Purge any Python references to the given UObject instance */
	void PurgeUnrealObjectReferences(const UObject* InObject, const bool bIncludeInnerObjects);

	/** Purge any Python references to the given UObject instances */
	void PurgeUnrealObjectReferences(const TArrayView<const UObject*>& InObjects, const bool bIncludeInnerObjects);

	/** Purge any Python references to any Unreal types generated from or for Python for the given asset path (eg, "/MyModule/Python/") */
	void PurgeUnrealGeneratedTypesForPath(FStringView AssetPath);

	/**
	 * Purge any Python references to any Unreal types generated from or for Python under any of the given asset paths (eg, "/MyModule/Python/").
	 * One pass for all the paths: the reference replacement and the garbage collection, whose cost scales with the total object count rather than
	 * with what is purged, are paid once rather than once per path. Equivalent to FlagUnrealGeneratedTypesForPurge then
	 * CollectPurgedUnrealGeneratedTypes back to back.
	 */
	void PurgeUnrealGeneratedTypesForPaths(TConstArrayView<FString> AssetPaths);

	/**
	 * The first half of PurgeUnrealGeneratedTypesForPaths: flag the types under the given asset paths and sever their ties to Python in both
	 * directions (the wrappers' pointers to them, and their own Python resources), without collecting. Lets the caller release more references
	 * first (unloading the Python modules of the content modules being torn down, whose globals are what usually still holds a flagged object) and then
	 * pay for one garbage collection with CollectPurgedUnrealGeneratedTypes.
	 */
	[[nodiscard]] FPyPendingTypePurge FlagUnrealGeneratedTypesForPurge(TConstArrayView<FString> AssetPaths);

	/** The second half of PurgeUnrealGeneratedTypesForPaths: collect garbage if anything was flagged, then report whatever survived and release its Python resources */
	void CollectPurgedUnrealGeneratedTypes(const FPyPendingTypePurge& PendingPurge);

	/** Purge any Python references to any Unreal types generated from or for Python */
	void PurgeUnrealGeneratedTypes();

	void Shutdown();

	//~ FGCObject interface
	virtual void AddReferencedObjects(FReferenceCollector& InCollector) override;
	virtual FString GetReferencerName() const override;

	/** Utility function to ARO a delegate instance */
	static void AddReferencedObjectsFromDelegate(FReferenceCollector& InCollector, FScriptDelegate& InDelegate);

	/** Utility function to ARO a multicast delegate instance */
	static void AddReferencedObjectsFromMulticastDelegate(FReferenceCollector& InCollector, const FMulticastScriptDelegate& InDelegate);

	/** Utility function to ARO all properties on a struct instance */
	static void AddReferencedObjectsFromStruct(FReferenceCollector& InCollector, const UStruct* InStruct, void* InStructAddr, const EPyReferenceCollectorFlags InFlags = EPyReferenceCollectorFlags::IncludeAll);

	/** Utility function to ARO the given property instance */
	static void AddReferencedObjectsFromProperty(FReferenceCollector& InCollector, const FProperty* InProp, void* InBaseAddr, const EPyReferenceCollectorFlags InFlags = EPyReferenceCollectorFlags::IncludeAll);

	/**
	 * Test whether the given property (or any property nested within it) references a struct that the given collector is purging, by running a local reference to each struct through the collector.
	 * This must be called before the property itself is passed to the collector, as a purging collector will null the struct on the property.
	 */
	static bool DoesPropertyReferencePurgedStruct(FReferenceCollector& InCollector, const FProperty* InProp);

private:
	/** Utility function to ARO all properties on a struct instance */
	static void AddReferencedObjectsFromStructInternal(FReferenceCollector& InCollector, const UStruct* InStruct, void* InStructAddr, const EPyReferenceCollectorFlags InFlags, bool& OutValueChanged);

	/** Utility function to ARO the given property instance */
	static void AddReferencedObjectsFromPropertyInternal(FReferenceCollector& InCollector, const FProperty* InProp, void* InBaseAddr, const EPyReferenceCollectorFlags InFlags, bool& OutValueChanged);

	/** Flag for purge any Unreal types generated from or for Python that pass any of the given path filters (eg, "/MyModule/Python/"), and sever the references to them. No filters flags everything. */
	FPyPendingTypePurge FlagUnrealGeneratedTypesForPurgeInternal(TConstArrayView<FString> PathFilters);

	/** Set of Python wrapped instances to ARO */
	TSet<FPyWrapperBase*> PythonWrappedInstances;
};

#endif	// WITH_PYTHON
