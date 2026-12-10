// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositePassMenuUtils.h"

#include "Exporters/Exporter.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Layers/CompositeLayerBase.h"
#include "Misc/Parse.h"
#include "Misc/StringOutputDevice.h"
#include "Passes/CompositePassMasking.h"
#include "Styling/SlateIconFinder.h"
#include "UnrealExporter.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"

namespace Composite::PassMenuUtils
{
	void BuildAddPassMenu(FMenuBuilder& InMenuBuilder, const FOnFilterPassClass& InOnFilterPassClass, const FOnPassClassPicked& InOnPassClassPicked)
	{
		TArray<UClass*> BasePassTypes;
		const bool bRecursive = false;
		GetDerivedClasses(UCompositePassBase::StaticClass(), BasePassTypes, bRecursive);

		auto ShouldSkipClass = [&InOnFilterPassClass](const UClass* InClass)
		{
			constexpr EClassFlags InvalidClassFlags = CLASS_Deprecated | CLASS_NewerVersionExists | CLASS_Abstract;
			if (InClass->HasAnyClassFlags(InvalidClassFlags) ||
				InClass->IsChildOf(UCompositeLayerBase::StaticClass()) ||
				InClass->GetName().StartsWith(TEXT("SKEL_")) ||
				InClass->GetName().StartsWith(TEXT("REINST_")))
			{
				return true;
			}

			return InOnFilterPassClass.IsBound() && InOnFilterPassClass.Execute(InClass);
		};

		auto MakePassPickedAction = [&InOnPassClassPicked](const UClass* InPassClass)
		{
			return FUIAction(FExecuteAction::CreateLambda([InOnPassClassPicked, InPassClass]
			{
				InOnPassClassPicked.ExecuteIfBound(InPassClass);
			}));
		};

		// Sort name overrides to allow some control over how passes are sorted
		static TMap<UClass*, FText> SortNameOverrides =
		{
			// Ultimatte masking pass should display just below regular masking pass in sort order, so override its sort name to "Masking|Ultimatte Masking"
			{
				UCompositePassUltimatteMasking::StaticClass(),
				FText::Format(FText::FromString(TEXT("{0}|{1}")), UCompositePassMasking::StaticClass()->GetDisplayNameText(), UCompositePassUltimatteMasking::StaticClass()->GetDisplayNameText())
			}
		};

		// Sort the types alphabetically based on their display name
		BasePassTypes.Sort([](const UClass& InClassA, const UClass& InClassB)
		{
			FText ADisplayName = SortNameOverrides.Contains(&InClassA) ? SortNameOverrides[&InClassA] : InClassA.GetDisplayNameText();
			FText BDisplayName = SortNameOverrides.Contains(&InClassB) ? SortNameOverrides[&InClassB] : InClassB.GetDisplayNameText();

			return ADisplayName.CompareToCaseIgnored(BDisplayName) < 0;
		});

		// Add the native child classes of UCompositePassBase to the menu first
		for (const UClass* BasePassType : BasePassTypes)
		{
			if (ShouldSkipClass(BasePassType))
			{
				continue;
			}

			InMenuBuilder.AddMenuEntry(
				BasePassType->GetDisplayNameText(),
				BasePassType->GetToolTipText(),
				FSlateIconFinder::FindIconForClass(BasePassType),
				MakePassPickedAction(BasePassType));
		}

		// Add any blueprint derived classes in a new section of the menu
		bool bHasAddedSeparator = false;
		for (const UClass* BasePassType : BasePassTypes)
		{
			TArray<UClass*> ChildPassTypes;
			GetDerivedClasses(BasePassType, ChildPassTypes);

			for (const UClass* ChildPassType : ChildPassTypes)
			{
				if (ShouldSkipClass(ChildPassType))
				{
					continue;
				}

				if (!bHasAddedSeparator)
				{
					InMenuBuilder.AddSeparator();
					bHasAddedSeparator = true;
				}

				InMenuBuilder.AddMenuEntry(
					ChildPassType->GetDisplayNameText(),
					ChildPassType->GetToolTipText(),
					FSlateIconFinder::FindIconForClass(ChildPassType),
					MakePassPickedAction(ChildPassType));
			}
		}
	}

	bool CopyObjectsToClipboard(const TArray<UObject*>& InObjectsToCopy)
	{
		if (InObjectsToCopy.IsEmpty())
		{
			return false;
		}

		UnMarkAllObjects(EObjectMark(OBJECTMARK_TagExp | OBJECTMARK_TagImp));

		FStringOutputDevice Archive;
		const FExportObjectInnerContext Context;

		bool bExportedAll = true;
		for (UObject* Object : InObjectsToCopy)
		{
			bExportedAll &= UExporter::ExportToOutputDevice(&Context, Object, nullptr, Archive, TEXT("copy"), 0, PPF_ExportsNotFullyQualified | PPF_Copy | PPF_Delimited, false, nullptr);
		}

		// A partial copy would replace the clipboard with only some of the objects, so keep the previous contents instead
		if (!bExportedAll || Archive.IsEmpty())
		{
			return false;
		}

		FPlatformApplicationMisc::ClipboardCopy(*Archive);

		// ClipboardCopy has no success result; Cut must not delete objects if their text did not reach the clipboard.
		FString ClipboardText;
		FPlatformApplicationMisc::ClipboardPaste(ClipboardText);
		return ClipboardText.Equals(Archive, ESearchCase::CaseSensitive);
	}
}

FCompositePassObjectTextFactory::FCompositePassObjectTextFactory()
	: FCustomizableTextObjectFactory(GWarn)
{
}

bool FCompositePassObjectTextFactory::CanCreateClass(UClass* ObjectClass, bool& bOmitSubObjs) const
{
	// Text with a class that doesn't resolve is rejected up front by HasUnresolvedClass, since the parser never asks about it
	if (!ObjectClass)
	{
		bOmitSubObjs = true;
		return false;
	}

	// Layers derive from passes but aren't passes. Callers read layer clipboard text as layers before trying passes, so the passes
	// inside copied layers are never pasted on their own.
	return ObjectClass->IsChildOf(UCompositePassBase::StaticClass()) && !ObjectClass->IsChildOf(UCompositeLayerBase::StaticClass())
		&& !ObjectClass->HasAnyClassFlags(CLASS_Abstract);
}

bool FCompositePassObjectTextFactory::HasUnresolvedClass(const FString& InText)
{
	const TCHAR* Buffer = *InText;
	FString Line;
	while (FParse::Line(&Buffer, Line))
	{
		const TCHAR* Str = *Line;
		FString ClassName;
		if (FParse::Command(&Str, TEXT("BEGIN")) && FParse::Command(&Str, TEXT("OBJECT")) && FParse::Value(Str, TEXT("CLASS="), ClassName))
		{
			// Resolved the same way the parser does, so this agrees with which objects it skips
			UClass* ObjectClass = nullptr;
			if (!ParseObject<UClass>(Str, TEXT("CLASS="), ObjectClass, nullptr) || !ObjectClass)
			{
				return true;
			}
		}
	}
	return false;
}

void FCompositePassObjectTextFactory::ProcessConstructedObject(UObject* NewObject)
{
	check(NewObject);

	if (UCompositePassBase* Pass = Cast<UCompositePassBase>(NewObject))
	{
		if (!Pass->IsA<UCompositeLayerBase>())
		{
			CompositePasses.Add(Pass);
		}
	}
}
