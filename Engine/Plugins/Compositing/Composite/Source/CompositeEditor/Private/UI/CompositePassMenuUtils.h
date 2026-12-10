// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "Factories.h"

class FMenuBuilder;
class UClass;
class UCompositePassBase;
class UObject;

namespace Composite::PassMenuUtils
{
	/** Raised when a pass class has been picked from an Add Pass menu */
	DECLARE_DELEGATE_OneParam(FOnPassClassPicked, const UClass*);

	/** Raised for each candidate pass class when building an Add Pass menu; return true to exclude the class from the menu */
	DECLARE_DELEGATE_RetVal_OneParam(bool, FOnFilterPassClass, const UClass*);

	/**
	 * Appends a menu entry for every concrete pass class to the menu, native classes first and blueprint-derived
	 * classes in a separated section. Deprecated, abstract, SKEL_/REINST_, and composite layer classes are always
	 * skipped; InOnFilterPassClass can exclude additional classes (e.g. types disallowed by the target pass list).
	 */
	void BuildAddPassMenu(FMenuBuilder& InMenuBuilder, const FOnFilterPassClass& InOnFilterPassClass, const FOnPassClassPicked& InOnPassClassPicked);

	/** Exports the specified objects to text. Returns true only if every export succeeds and the clipboard reads back the exported text. */
	bool CopyObjectsToClipboard(const TArray<UObject*>& InObjectsToCopy);
}

/** Text object factory that reconstructs composite passes (excluding composite layers) from clipboard text */
class FCompositePassObjectTextFactory : public FCustomizableTextObjectFactory
{
public:
	FCompositePassObjectTextFactory();

	//~ Begin FCustomizableTextObjectFactory interface
	virtual bool CanCreateClass(UClass* ObjectClass, bool& bOmitSubObjs) const override;
	virtual void ProcessConstructedObject(UObject* NewObject) override;
	//~ End FCustomizableTextObjectFactory interface

	/**
	 * Gets whether the text has an object whose class can't be found or loaded (e.g. a Blueprint layer whose asset is gone).
	 * The parser skips such an object but still reads the objects nested in it, so its passes would paste on their own.
	 */
	static bool HasUnresolvedClass(const FString& InText);

public:
	/** The passes that were reconstructed from the processed text */
	TArray<UCompositePassBase*> CompositePasses;
};
