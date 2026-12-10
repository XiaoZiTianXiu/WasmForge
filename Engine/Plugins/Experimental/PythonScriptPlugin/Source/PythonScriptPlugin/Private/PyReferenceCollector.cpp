// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PyReferenceCollector.h"
#include "PyWrapperTypeRegistry.h"
#include "PyWrapperBase.h"
#include "PyWrapperObject.h"
#include "PyWrapperStruct.h"
#include "PyWrapperEnum.h"
#include "PyWrapperDelegate.h"
#include "PyGIL.h"
#include "Algo/AnyOf.h"
#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Misc/CoreDelegates.h"
#include "Misc/StringBuilder.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectHash.h"
#include "UObject/PropertyOptional.h"
#include "UObject/PurgingReferenceCollector.h"

#if WITH_EDITOR
#include "CoreGlobals.h"
#include "ObjectTools.h"
#endif

#if WITH_PYTHON

FPyReferenceCollector& FPyReferenceCollector::Get()
{
	static FPyReferenceCollector Instance;
	return Instance;
}

void FPyReferenceCollector::AddWrappedInstance(FPyWrapperBase* InInstance)
{
	PythonWrappedInstances.Add(InInstance);
}

void FPyReferenceCollector::RemoveWrappedInstance(FPyWrapperBase* InInstance)
{
	PythonWrappedInstances.Remove(InInstance);
}

void FPyReferenceCollector::RetypeWrappedObjectInstances(PyTypeObject* InOldType, PyTypeObject* InNewType)
{
	FPyScopedGIL GIL;

	// Only object wrappers can be retyped, the loop below casts every instance of InOldType
	check(PyType_IsSubtype(InOldType, &PyWrapperObjectType) && PyType_IsSubtype(InNewType, &PyWrapperObjectType));

	for (FPyWrapperBase* PythonWrappedInstance : PythonWrappedInstances)
	{
		// If we are not mapped to the old type skip me
		if (Py_TYPE(PythonWrappedInstance) != InOldType)
		{
			continue;
		}

		FPyWrapperObject* Self = static_cast<FPyWrapperObject*>(PythonWrappedInstance);
		FPyWrapperObject::RetypeInstance(Self, Self->ObjectInstance, InNewType);
	}
}

void FPyReferenceCollector::PurgeWrappedObjectInstancesOfType(PyTypeObject* InType)
{
	TArray<const UObject*> ObjectsToPurge;
	{
		FPyScopedGIL GIL;

		check(PyType_IsSubtype(InType, &PyWrapperObjectType));

		for (FPyWrapperBase* PythonWrappedInstance : PythonWrappedInstances)
		{
			// Only an exact match, as a type regenerated in place (eg, a reparented child Blueprint) can still have a stale Python base
			if (Py_TYPE(PythonWrappedInstance) == InType)
			{
				if (const UObject* ObjectInstance = static_cast<FPyWrapperObject*>(PythonWrappedInstance)->ObjectInstance)
				{
					ObjectsToPurge.Add(ObjectInstance);
				}
			}
		}
	}

	if (ObjectsToPurge.Num() > 0)
	{
		PurgeUnrealObjectReferences(ObjectsToPurge, /*bIncludeInnerObjects*/true);
	}
}

void FPyReferenceCollector::ForEachWrappedInstanceOfType(PyTypeObject* InType, TFunctionRef<void(FPyWrapperBase*)> InFunc)
{
	FPyScopedGIL GIL;

	for (FPyWrapperBase* PythonWrappedInstance : PythonWrappedInstances)
	{
		if (Py_TYPE(PythonWrappedInstance) == InType)
		{
			InFunc(PythonWrappedInstance);
		}
	}
}

void FPyReferenceCollector::AddReferencedObjects(FReferenceCollector& InCollector)
{
	if (!PythonWrappedInstances.IsEmpty())
	{
		FPyScopedGIL GIL;
		for (FPyWrapperBase* PythonWrappedInstance : PythonWrappedInstances)
		{
			FPyWrapperBaseMetaData* PythonWrappedInstanceMetaData = FPyWrapperBaseMetaData::GetMetaData(PythonWrappedInstance);
			if (!PythonWrappedInstanceMetaData)
			{
				// A generated type loses its meta-data when its asset is deleted or stops compiling, but instances of that type can outlive it
				// and still point at their object or struct, so report them through the base type's meta-data instead (otherwise GC would free
				// the object from under the wrapper, leaving it dangling)
				if (PyType_IsSubtype(Py_TYPE(PythonWrappedInstance), &PyWrapperObjectType))
				{
					PythonWrappedInstanceMetaData = FPyWrapperBaseMetaData::GetMetaData(&PyWrapperObjectType);
				}
				else if (PyType_IsSubtype(Py_TYPE(PythonWrappedInstance), &PyWrapperStructType))
				{
					PythonWrappedInstanceMetaData = FPyWrapperBaseMetaData::GetMetaData(&PyWrapperStructType);
				}
			}
			if (PythonWrappedInstanceMetaData)
			{
				PythonWrappedInstanceMetaData->AddInstanceReferencedObjects(PythonWrappedInstance, InCollector);
			}
		}
	}
}

FString FPyReferenceCollector::GetReferencerName() const
{
	return TEXT("FPyReferenceCollector");
}

void FPyReferenceCollector::PurgeUnrealObjectReferences(const UObject* InObject, const bool bIncludeInnerObjects)
{
	PurgeUnrealObjectReferences(TArrayView<const UObject*>(&InObject, 1), bIncludeInnerObjects);
}

void FPyReferenceCollector::PurgeUnrealObjectReferences(const TArrayView<const UObject*>& InObjects, const bool bIncludeInnerObjects)
{
	FPurgingReferenceCollector PurgingReferenceCollector;

	for (const UObject* Object : InObjects)
	{
		PurgingReferenceCollector.AddObjectToPurge(Object);

		if (bIncludeInnerObjects)
		{
			ForEachObjectWithOuter(Object, [&PurgingReferenceCollector](UObject* InnerObject)
			{
				PurgingReferenceCollector.AddObjectToPurge(InnerObject);
			}, EGetObjectsFlags::IncludeNestedObjects);
		}
	}

	if (PurgingReferenceCollector.HasObjectToPurge())
	{
		AddReferencedObjects(PurgingReferenceCollector);
	}
}

void FPyReferenceCollector::PurgeUnrealGeneratedTypes()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPyReferenceCollector::PurgeUnrealGeneratedTypes)
	CollectPurgedUnrealGeneratedTypes(FlagUnrealGeneratedTypesForPurgeInternal(TConstArrayView<FString>()));
}

void FPyReferenceCollector::PurgeUnrealGeneratedTypesForPath(FStringView AssetPath)
{
	const FString AssetPathString(AssetPath);
	PurgeUnrealGeneratedTypesForPaths(MakeArrayView(&AssetPathString, 1));
}

void FPyReferenceCollector::PurgeUnrealGeneratedTypesForPaths(TConstArrayView<FString> AssetPaths)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPyReferenceCollector::PurgeUnrealGeneratedTypesForPaths)
	CollectPurgedUnrealGeneratedTypes(FlagUnrealGeneratedTypesForPurge(AssetPaths));
}

FPyPendingTypePurge FPyReferenceCollector::FlagUnrealGeneratedTypesForPurge(TConstArrayView<FString> AssetPaths)
{
	checkf(!AssetPaths.IsEmpty(), TEXT("A path-filtered purge must be passed at least one asset path (PurgeUnrealGeneratedTypes purges everything)"));
	for (const FString& AssetPath : AssetPaths)
	{
		checkf(!AssetPath.IsEmpty(), TEXT("A path-filtered purge must be passed valid asset paths"));
		checkf(AssetPath[AssetPath.Len() - 1] == TEXT('/'), TEXT("A path-filtered purge must be passed asset paths that end in /"));
	}
	return FlagUnrealGeneratedTypesForPurgeInternal(AssetPaths);
}

FPyPendingTypePurge FPyReferenceCollector::FlagUnrealGeneratedTypesForPurgeInternal(TConstArrayView<FString> PathFilters)
{
#if CPUPROFILERTRACE_ENABLED
	TStringBuilder<256> TraceScopeName;
	if (PathFilters.Num() > 1)
	{
		TraceScopeName.Appendf(TEXT("FPyReferenceCollector::FlagUnrealGeneratedTypesForPurge(%d package roots)"), PathFilters.Num());
	}
	else
	{
		TraceScopeName.Appendf(TEXT("FPyReferenceCollector::FlagUnrealGeneratedTypesForPurge(%s)"), PathFilters.IsEmpty() ? TEXT("") : *PathFilters[0]);
	}
	TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(TraceScopeName.ToString());
#endif

	auto DoesTypePassFilter =
		[PathFilters](const UObject* Type)
		{
			if (PathFilters.IsEmpty())
			{
				return true;
			}

			FNameBuilder PackageName(Type->GetPackage()->GetFName());
			const FStringView PackageNameView = PackageName.ToView();
			return Algo::AnyOf(PathFilters, [PackageNameView](const FString& PathFilter) { return PackageNameView.StartsWith(PathFilter, ESearchCase::IgnoreCase); });
		};

	FPurgingReferenceCollector PurgingReferenceCollector;
	FPyPendingTypePurge PendingPurge;
	TArray<UObject*> ObjectsToUnload;

	TMap<UObject*, UObjectRedirector*> ReverseRedirectorMapping;
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FPyReferenceCollector::BuildReverseRedirectorMapping)
		ForEachObjectOfClass(UObjectRedirector::StaticClass(), [&ReverseRedirectorMapping](UObject* InObject)
		{
			UObjectRedirector* Redirector = CastChecked<UObjectRedirector>(InObject);
			if (Redirector->DestinationObject)
			{
				ReverseRedirectorMapping.Add(Redirector->DestinationObject, Redirector);
			}
		});
	}

	auto FlagObjectForPurge = [&PurgingReferenceCollector, &PendingPurge, &ObjectsToUnload, &ReverseRedirectorMapping](UObject* InObject, const bool bMarkPendingKill)
	{
		check(!InObject->HasAnyInternalFlags(EInternalObjectFlags::Native));

		if (InObject->IsRooted())
		{
			InObject->RemoveFromRoot();
		}
		InObject->ClearFlags(RF_Public | RF_Standalone);

		if (!InObject->HasAnyFlags(RF_ClassDefaultObject))
		{
			if (bMarkPendingKill)
			{
				InObject->MarkAsGarbage();
			}
			PendingPurge.FlaggedObjects.Add(InObject);
		}

		if (UObjectRedirector* Redirector = ReverseRedirectorMapping.FindRef(InObject))
		{
			check(Redirector->DestinationObject == InObject);
			Redirector->DestinationObject = nullptr;
			Redirector->ClearFlags(RF_Public | RF_Standalone);
		}

		PurgingReferenceCollector.AddObjectToPurge(InObject);
		ObjectsToUnload.Add(InObject);
	};

	// Clean-up Python generated class types and instances
	// The class types are instances of UPythonGeneratedClass
#if WITH_EDITOR
	TArray<UObject*> PythonObjectInstancesToReplaceWithNull;
#endif	// WITH_EDITOR
	TSet<const UClass*> PurgedClasses;
	auto PurgeGeneratedClass = [&FlagObjectForPurge, &PythonObjectInstancesToReplaceWithNull, &PurgedClasses](UPythonGeneratedClass* InPythonGeneratedClass)
	{
		PurgedClasses.Add(InPythonGeneratedClass);

		// Generated classes are kept alive by the FPyWrapperTypeRegistry ARO, so unregister the type from FPyWrapperTypeRegistry
		InPythonGeneratedClass->UnregisterGeneratedType();

		FlagObjectForPurge(InPythonGeneratedClass, /*bMarkPendingKill*/false);
		ForEachObjectOfClass(InPythonGeneratedClass,
			[&FlagObjectForPurge, &PythonObjectInstancesToReplaceWithNull](UObject* InInnerObject)
			{
#if WITH_EDITOR
				if (!InInnerObject->HasAnyFlags(RF_ClassDefaultObject))
				{
					PythonObjectInstancesToReplaceWithNull.Add(InInnerObject);
				}
#endif	// WITH_EDITOR
				FlagObjectForPurge(InInnerObject, /*bMarkPendingKill*/true);
			}, false, RF_NoFlags, EInternalObjectFlags::Native);
	};
	{
		ForEachObjectOfClass(UPythonGeneratedClass::StaticClass(), [&PurgeGeneratedClass, &DoesTypePassFilter](UObject* InObject)
		{
			UPythonGeneratedClass* PythonGeneratedClass = CastChecked<UPythonGeneratedClass>(InObject);
			if (DoesTypePassFilter(PythonGeneratedClass))
			{
				PurgeGeneratedClass(PythonGeneratedClass);
			}
		}, false, RF_ClassDefaultObject, EInternalObjectFlags::Native);
	}

	// Cross-content module subclasses cannot outlive their superclass. Walking every ancestor finds all descendants in one pass.
	if (!PathFilters.IsEmpty() && !PurgedClasses.IsEmpty())
	{
		TArray<UPythonGeneratedClass*> DerivedClassesToPurge;
		ForEachObjectOfClass(UPythonGeneratedClass::StaticClass(), [&PurgedClasses, &DerivedClassesToPurge](UObject* InObject)
		{
			UPythonGeneratedClass* PythonGeneratedClass = CastChecked<UPythonGeneratedClass>(InObject);
			if (PurgedClasses.Contains(PythonGeneratedClass))
			{
				return;
			}
			for (const UClass* SuperClass = PythonGeneratedClass->GetSuperClass(); SuperClass; SuperClass = SuperClass->GetSuperClass())
			{
				if (PurgedClasses.Contains(SuperClass))
				{
					UE_LOGF(LogPython, Warning, "Python generated class '%ls' derives from '%ls', which is being purged with its content module, so it is being purged too", *PythonGeneratedClass->GetPathName(), *SuperClass->GetPathName());
					DerivedClassesToPurge.Add(PythonGeneratedClass);
					return;
				}
			}
		}, false, RF_ClassDefaultObject, EInternalObjectFlags::Native);

		for (UPythonGeneratedClass* DerivedClass : DerivedClassesToPurge)
		{
			PurgeGeneratedClass(DerivedClass);
		}
	}

	// Clean-up Python generated struct types
	// The struct types are instances of UPythonGeneratedStruct
	{
		ForEachObjectOfClass(UPythonGeneratedStruct::StaticClass(), [&FlagObjectForPurge, &DoesTypePassFilter](UObject* InObject)
		{
			UPythonGeneratedStruct* PythonGeneratedStruct = CastChecked<UPythonGeneratedStruct>(InObject);
			if (DoesTypePassFilter(PythonGeneratedStruct))
			{
				// Generated structs are kept alive by the FPyWrapperTypeRegistry ARO, so unregister the type from FPyWrapperTypeRegistry
				PythonGeneratedStruct->UnregisterGeneratedType();

				FlagObjectForPurge(InObject, /*bMarkPendingKill*/false);
			}
		}, false, RF_ClassDefaultObject, EInternalObjectFlags::Native);
	}

	// Clean-up Python generated enum types
	// The enum types are instances of UPythonGeneratedEnum
	{
		ForEachObjectOfClass(UPythonGeneratedEnum::StaticClass(), [&FlagObjectForPurge, &DoesTypePassFilter](UObject* InObject)
		{
			UPythonGeneratedEnum* PythonGeneratedEnum = CastChecked<UPythonGeneratedEnum>(InObject);
			if (DoesTypePassFilter(PythonGeneratedEnum))
			{
				// Generated enums are kept alive by the FPyWrapperTypeRegistry ARO, so unregister the type from FPyWrapperTypeRegistry
				PythonGeneratedEnum->UnregisterGeneratedType();

				FlagObjectForPurge(InObject, /*bMarkPendingKill*/false);
			}
		}, false, RF_ClassDefaultObject, EInternalObjectFlags::Native);
	}

	// Clean-up Python callable types and instances
	// The callable types all derive directly from UPythonCallableForDelegate
	if (PathFilters.IsEmpty()) // UPythonCallableForDelegate are all in the transient package, so can be skipped for a module path filter since they won't match anything, nor cause a GC leak
	{
		TArray<UClass*> PythonCallableClasses;
		GetDerivedClasses(UPythonCallableForDelegate::StaticClass(), PythonCallableClasses, true);

		for (UClass* PythonCallableClass : PythonCallableClasses)
		{
			// The classes themselves don't hold Python resources, so it's not imperative that 
			// they are destroyed, but we don't need them anymore so attempt to let them die
			PythonCallableClass->ClearFlags(RF_Public | RF_Standalone);

			ForEachObjectOfClass(PythonCallableClass, [&FlagObjectForPurge](UObject* InObject)
			{
				FlagObjectForPurge(InObject, /*bMarkPendingKill*/true);
			}, false, RF_NoFlags, EInternalObjectFlags::Native);
		}
	}

	// Clean-up Python object handles
	// The handles are instances of UPythonObjectHandle
	if (PathFilters.IsEmpty()) // UPythonObjectHandle are all in the transient package, so can be skipped for a module path filter since they won't match anything, nor cause a GC leak
	{
		ForEachObjectOfClass(UPythonObjectHandle::StaticClass(), [&FlagObjectForPurge](UObject* InObject)
		{
			FlagObjectForPurge(InObject, /*bMarkPendingKill*/false);
		}, false, RF_ClassDefaultObject, EInternalObjectFlags::Native);
	}

	PendingPurge.bHasObjectsToPurge = PurgingReferenceCollector.HasObjectToPurge();
	if (PendingPurge.bHasObjectsToPurge)
	{
		// Registry listeners can refresh editor assets after editor subsystems have shut down.
		if (!IsEngineExitRequested())
		{
			FCoreDelegates::CleanupUnloadingObjects.Broadcast(ObjectsToUnload);
		}

#if WITH_EDITOR
		// Only do the reference cleaning when the editor is not shutting down to avoid wasting time.
		if (!PythonObjectInstancesToReplaceWithNull.IsEmpty() && !IsEngineExitRequested())
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(FPyReferenceCollector::ForceReplaceReferences)
			ObjectTools::ForceReplaceReferences(nullptr, PythonObjectInstancesToReplaceWithNull);
		}
#endif	// WITH_EDITOR
		// Python finalizers must not see wrappers pointing to garbage objects.
		AddReferencedObjects(PurgingReferenceCollector);

		// Release Python references before checking module lifetimes.
		for (const FWeakObjectPtr& FlaggedObject : PendingPurge.FlaggedObjects)
		{
			if (IPythonResourceOwner* PythonResourceOwner = Cast<IPythonResourceOwner>(FlaggedObject.Get()))
			{
				PythonResourceOwner->ReleasePythonResources();
			}
		}
	}

	return PendingPurge;
}

void FPyReferenceCollector::CollectPurgedUnrealGeneratedTypes(const FPyPendingTypePurge& PendingPurge)
{
	if (!PendingPurge.bHasObjectsToPurge)
	{
		return;
	}

	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FPyReferenceCollector::CollectGarbage)
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	}

	for (const FWeakObjectPtr& FlaggedObject : PendingPurge.FlaggedObjects)
	{
		if (UObject* FailedToPurgeObject = FlaggedObject.Get())
		{
			if (IPythonResourceOwner* PythonResourceOwner = Cast<IPythonResourceOwner>(FailedToPurgeObject))
			{
				UE_LOGF(LogPython, Display, "Object '%ls' was externally referenced during Python resource cleanup and could not be destroyed. Its Python resources have been released.", *FailedToPurgeObject->GetPathName());
				PythonResourceOwner->ReleasePythonResources();
			}
			else
			{
				UE_LOGF(LogPython, Warning, "Object '%ls' was externally referenced during Python resource cleanup and could not be cleaned up gracefully. This may lead to crashes!", *FailedToPurgeObject->GetPathName());
			}
		}
	}
}

void FPyReferenceCollector::Shutdown()
{
	PythonWrappedInstances.Reset();
}

void FPyReferenceCollector::AddReferencedObjectsFromDelegate(FReferenceCollector& InCollector, FScriptDelegate& InDelegate)
{
	// Keep the delegate object alive if it's using a Python proxy instance
	if (UPythonCallableForDelegate* PythonCallableForDelegate = Cast<UPythonCallableForDelegate>(InDelegate.GetUObject()))
	{
		TWeakObjectPtr<UPythonCallableForDelegate> Ptr{PythonCallableForDelegate};
		InCollector.AddReferencedObject(Ptr);
	}
}

void FPyReferenceCollector::AddReferencedObjectsFromMulticastDelegate(FReferenceCollector& InCollector, const FMulticastScriptDelegate& InDelegate)
{
	// Keep the delegate objects alive if they're using a Python proxy instance
	// We have to use the EvenIfUnreachable variant here as the objects are speculatively marked as unreachable during GC
	for (UObject* DelegateObj : InDelegate.GetAllObjectsEvenIfUnreachable())
	{
		if (UPythonCallableForDelegate* PythonCallableForDelegate = Cast<UPythonCallableForDelegate>(DelegateObj))
		{
			TWeakObjectPtr<UPythonCallableForDelegate> Ptr{PythonCallableForDelegate};
			InCollector.AddReferencedObject(Ptr);
		}
	}
}

void FPyReferenceCollector::AddReferencedObjectsFromStruct(FReferenceCollector& InCollector, const UStruct* InStruct, void* InStructAddr, const EPyReferenceCollectorFlags InFlags)
{
	bool bUnused = false;
	AddReferencedObjectsFromStructInternal(InCollector, InStruct, InStructAddr, InFlags, bUnused);
}

void FPyReferenceCollector::AddReferencedObjectsFromProperty(FReferenceCollector& InCollector, const FProperty* InProp, void* InBaseAddr, const EPyReferenceCollectorFlags InFlags)
{
	bool bUnused = false;
	AddReferencedObjectsFromPropertyInternal(InCollector, InProp, InBaseAddr, InFlags, bUnused);
}

bool FPyReferenceCollector::DoesPropertyReferencePurgedStruct(FReferenceCollector& InCollector, const FProperty* InProp)
{
	if (const FStructProperty* StructProp = CastField<FStructProperty>(InProp))
	{
		// Use a local reference so that the property isn't modified, and see if the collector cleared or replaced it (eg, because it is being purged)
		UScriptStruct* Struct = StructProp->Struct;
		if (!Struct)
		{
			return true;
		}

		TObjectPtr<UObject> StructObject = Struct;
		InCollector.AddReferencedObject(StructObject);
		return StructObject != Struct;
	}

	if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(InProp))
	{
		return DoesPropertyReferencePurgedStruct(InCollector, ArrayProp->Inner);
	}

	if (const FSetProperty* SetProp = CastField<FSetProperty>(InProp))
	{
		return DoesPropertyReferencePurgedStruct(InCollector, SetProp->ElementProp);
	}

	if (const FMapProperty* MapProp = CastField<FMapProperty>(InProp))
	{
		return DoesPropertyReferencePurgedStruct(InCollector, MapProp->KeyProp) || DoesPropertyReferencePurgedStruct(InCollector, MapProp->ValueProp);
	}

	if (const FOptionalProperty* OptionalProp = CastField<FOptionalProperty>(InProp))
	{
		return DoesPropertyReferencePurgedStruct(InCollector, OptionalProp->GetValueProperty());
	}

	return false;
}

void FPyReferenceCollector::AddReferencedObjectsFromStructInternal(FReferenceCollector& InCollector, const UStruct* InStruct, void* InStructAddr, const EPyReferenceCollectorFlags InFlags, bool& OutValueChanged)
{
	for (TFieldIterator<const FProperty> PropIt(InStruct); PropIt; ++PropIt)
	{
		AddReferencedObjectsFromPropertyInternal(InCollector, *PropIt, InStructAddr, InFlags, OutValueChanged);
	}

	// FInstancedStruct has no reflected properties for the struct it holds (neither its type nor its value), so report
	// the type and walk into the value directly
	if (EnumHasAnyFlags(InFlags, EPyReferenceCollectorFlags::IncludeStructs) && InStruct->IsChildOf(FInstancedStruct::StaticStruct()))
	{
		FInstancedStruct& InstancedStruct = *static_cast<FInstancedStruct*>(InStructAddr);
		if (const UScriptStruct* ValueStruct = InstancedStruct.GetScriptStruct())
		{
			TObjectPtr<UObject> ValueStructObject = const_cast<UScriptStruct*>(ValueStruct);
			InCollector.AddReferencedObject(ValueStructObject);
			if (ValueStructObject != ValueStruct)
			{
				// the collector cleared or replaced the type (e.g. it is being purged); the value can't outlive its type
				OutValueChanged = true;
				InstancedStruct.Reset();
				return;
			}

			AddReferencedObjectsFromStructInternal(InCollector, ValueStruct, InstancedStruct.GetMutableMemory(), InFlags, OutValueChanged);
		}
	}
}

void FPyReferenceCollector::AddReferencedObjectsFromPropertyInternal(FReferenceCollector& InCollector, const FProperty* InProp, void* InBaseAddr, const EPyReferenceCollectorFlags InFlags, bool& OutValueChanged)
{
	if (const FObjectProperty* CastProp = CastField<FObjectProperty>(InProp))
	{
		if (EnumHasAnyFlags(InFlags, EPyReferenceCollectorFlags::IncludeObjects))
		{
			for (int32 ArrIndex = 0; ArrIndex < InProp->ArrayDim; ++ArrIndex)
			{
				void* ObjValuePtr = CastProp->ContainerPtrToValuePtr<void>(InBaseAddr, ArrIndex);
				UObject* CurObjVal = CastProp->GetObjectPropertyValue(ObjValuePtr);
				if (CurObjVal)
				{
					TObjectPtr<UObject> NewObjVal = CurObjVal;
					InCollector.AddReferencedObject(NewObjVal);

					if (NewObjVal != CurObjVal)
					{
						OutValueChanged = true;
						CastProp->SetObjectPropertyValue(ObjValuePtr, NewObjVal);
					}
				}
			}
		}
		return;
	}

	if (const FInterfaceProperty* CastProp = CastField<FInterfaceProperty>(InProp))
	{
		if (EnumHasAnyFlags(InFlags, EPyReferenceCollectorFlags::IncludeInterfaces))
		{
			for (int32 ArrIndex = 0; ArrIndex < InProp->ArrayDim; ++ArrIndex)
			{
				void* ValuePtr = CastProp->ContainerPtrToValuePtr<void>(InBaseAddr, ArrIndex);
				UObject* CurObjVal = CastProp->GetPropertyValue(ValuePtr).GetObject();
				if (CurObjVal)
				{
					TObjectPtr<UObject> NewObjVal = CurObjVal;
					InCollector.AddReferencedObject(NewObjVal);

					if (NewObjVal != CurObjVal)
					{
						OutValueChanged = true;
						CastProp->SetPropertyValue(ValuePtr, FScriptInterface(NewObjVal, NewObjVal ? NewObjVal->GetInterfaceAddress(CastProp->InterfaceClass) : nullptr));
					}
				}
			}
		}
		return;
	}

	if (const FStructProperty* CastProp = CastField<FStructProperty>(InProp))
	{
		if (EnumHasAnyFlags(InFlags, EPyReferenceCollectorFlags::IncludeStructs))
		{
			for (int32 ArrIndex = 0; ArrIndex < InProp->ArrayDim; ++ArrIndex)
			{
				AddReferencedObjectsFromStructInternal(InCollector, CastProp->Struct, CastProp->ContainerPtrToValuePtr<void>(InBaseAddr, ArrIndex), InFlags, OutValueChanged);
			}
		}
		return;
	}

	if (const FDelegateProperty* CastProp = CastField<FDelegateProperty>(InProp))
	{
		if (EnumHasAnyFlags(InFlags, EPyReferenceCollectorFlags::IncludeDelegates))
		{
			for (int32 ArrIndex = 0; ArrIndex < InProp->ArrayDim; ++ArrIndex)
			{
				FScriptDelegate* Value = CastProp->GetPropertyValuePtr(CastProp->ContainerPtrToValuePtr<void>(InBaseAddr, ArrIndex));
				AddReferencedObjectsFromDelegate(InCollector, *Value);
			}
		}
		return;
	}

	if (const FMulticastDelegateProperty* CastProp = CastField<FMulticastDelegateProperty>(InProp))
	{
		if (EnumHasAnyFlags(InFlags, EPyReferenceCollectorFlags::IncludeDelegates))
		{
			for (int32 ArrIndex = 0; ArrIndex < InProp->ArrayDim; ++ArrIndex)
			{
				if (const FMulticastScriptDelegate* Value = CastProp->GetMulticastDelegate(CastProp->ContainerPtrToValuePtr<void>(InBaseAddr, ArrIndex)))
				{
					AddReferencedObjectsFromMulticastDelegate(InCollector, *Value);
				}
			}
		}
		return;
	}

	if (const FArrayProperty* CastProp = CastField<FArrayProperty>(InProp))
	{
		if (EnumHasAnyFlags(InFlags, EPyReferenceCollectorFlags::IncludeArrays))
		{
			for (int32 ArrIndex = 0; ArrIndex < InProp->ArrayDim; ++ArrIndex)
			{
				FScriptArrayHelper_InContainer ScriptArrayHelper(CastProp, InBaseAddr, ArrIndex);

				const int32 ElementCount = ScriptArrayHelper.Num();
				for (int32 ElementIndex = 0; ElementIndex < ElementCount; ++ElementIndex)
				{
					AddReferencedObjectsFromPropertyInternal(InCollector, CastProp->Inner, ScriptArrayHelper.GetRawPtr(ElementIndex), InFlags, OutValueChanged);
				}
			}
		}
		return;
	}

	if (const FSetProperty* CastProp = CastField<FSetProperty>(InProp))
	{
		if (EnumHasAnyFlags(InFlags, EPyReferenceCollectorFlags::IncludeSets))
		{
			for (int32 ArrIndex = 0; ArrIndex < InProp->ArrayDim; ++ArrIndex)
			{
				bool bSetValuesChanged = false;
				FScriptSetHelper_InContainer ScriptSetHelper(CastProp, InBaseAddr, ArrIndex);
				for (FScriptSetHelper::FIterator It(ScriptSetHelper); It; ++It)
				{
					AddReferencedObjectsFromPropertyInternal(InCollector, ScriptSetHelper.GetElementProperty(), ScriptSetHelper.GetElementPtr(It), InFlags, bSetValuesChanged);
				}

				if (bSetValuesChanged)
				{
					OutValueChanged = true;
					ScriptSetHelper.Rehash();
				}
			}
		}
		return;
	}

	if (const FMapProperty* CastProp = CastField<FMapProperty>(InProp))
	{
		if (EnumHasAnyFlags(InFlags, EPyReferenceCollectorFlags::IncludeMaps))
		{
			for (int32 ArrIndex = 0; ArrIndex < InProp->ArrayDim; ++ArrIndex)
			{
				bool bMapKeysChanged = false;
				bool bMapValuesChanged = false;
				FScriptMapHelper_InContainer ScriptMapHelper(CastProp, InBaseAddr, ArrIndex);

				for (FScriptMapHelper::FIterator It(ScriptMapHelper); It; ++It)
				{
					// Note: We use the pair pointer below as AddReferencedObjectsFromPropertyInternal expects a base address and the key/value property will apply the correct offset from the base
					AddReferencedObjectsFromPropertyInternal(InCollector, ScriptMapHelper.GetKeyProperty(), ScriptMapHelper.GetPairPtr(It), InFlags, bMapKeysChanged);
					AddReferencedObjectsFromPropertyInternal(InCollector, ScriptMapHelper.GetValueProperty(), ScriptMapHelper.GetPairPtr(It), InFlags, bMapValuesChanged);
				}

				if (bMapKeysChanged || bMapValuesChanged)
				{
					OutValueChanged = true;
					if (bMapKeysChanged)
					{
						ScriptMapHelper.Rehash();
					}
				}
			}
		}
		return;
	}

	if (const FOptionalProperty* CastProp = CastField<FOptionalProperty>(InProp))
	{
		for (int32 ArrIndex = 0; ArrIndex < InProp->ArrayDim; ++ArrIndex)
		{
			void* ValuePtr = CastProp->ContainerPtrToValuePtr<void>(InBaseAddr, ArrIndex);
			if (CastProp->IsSet(ValuePtr))
			{
				AddReferencedObjectsFromPropertyInternal(InCollector, CastProp->GetValueProperty(), CastProp->GetValuePointerForReadOrReplace(ValuePtr), InFlags, OutValueChanged);
			}
		}
		return;
	}
}

#endif	// WITH_PYTHON
