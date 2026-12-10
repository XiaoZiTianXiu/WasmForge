// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ClassViewerFilter.h"
#include "UObject/VerseClassProperty.h"
#include "VerseVM/VVMVerseClass.h"

class FVerseConcreteClassFilter : public IClassViewerFilter
{
	// Filter for Verse classes only such that all classes must have or inherit explicit concrete-ness
public:
	virtual bool IsClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const UClass* InClass, TSharedRef<FClassViewerFilterFuncs> InFilterFuncs) override
	{
		return FVerseClassProperty::StaticIsClassConcrete(InClass);
	}

	virtual bool IsUnloadedClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const TSharedRef<const class IUnloadedBlueprintData> InUnloadedClassData, TSharedRef<class FClassViewerFilterFuncs> InFilterFuncs) override
	{
		return false;
	}
};

class FVerseCastableClassFilter : public IClassViewerFilter
{
	// Filter for Verse classes only such that all classes must have or inherit explicit castable-ness
public:
	virtual bool IsClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const UClass* InClass, TSharedRef<FClassViewerFilterFuncs> InFilterFuncs) override
	{
		return FVerseClassProperty::StaticIsClassCastable(InClass);
	}

	virtual bool IsUnloadedClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const TSharedRef<const class IUnloadedBlueprintData> InUnloadedClassData, TSharedRef<class FClassViewerFilterFuncs> InFilterFuncs) override
	{
		return false;
	}
};
