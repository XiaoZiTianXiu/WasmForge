// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CompositeMediaProfileConsumer.h"

#include "Engine/Texture.h"
#include "Misc/AutomationTest.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectIterator.h"

namespace UE::Composite::Tests
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeMediaProfileConsumerCoverageTest,
		"Composite.UnitTests.MediaProfileConsumerCoverage",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FCompositeMediaProfileConsumerCoverageTest::RunTest(const FString& Parameter)
	{
		// Every Composite class exposing a texture picker that accepts a UMediaTexture must implement
		// ICompositeMediaProfileConsumer, so MediaProfileSource::RefreshOpenSources can auto-activate the Media
		// Profile source. This guard turns a forgotten wiring — otherwise a silent black frame at
		// runtime — into a build-time test failure that names the offending class and property.
		static const FName CompositeScriptPackage(TEXT("/Script/Composite"));
		const UClass* ConsumerInterface = UCompositeMediaProfileConsumer::StaticClass();

		int32 PickersChecked = 0;

		for (TObjectIterator<UClass> ClassIt; ClassIt; ++ClassIt)
		{
			UClass* Class = *ClassIt;

			// Native Composite-module classes only (excludes the CompositeEditor module and any
			// Blueprint-generated subclasses, which live in other packages).
			if (Class->GetPackage()->GetFName() != CompositeScriptPackage)
			{
				continue;
			}

			if (Class->HasAnyClassFlags(CLASS_Deprecated))
			{
				continue;
			}

			// ExcludeSuper: only the class that DECLARES the picker is required to implement the
			// interface; subclasses inherit the implementation, so we must not re-flag them.
			for (TFieldIterator<FObjectPropertyBase> PropIt(Class, EFieldIteratorFlags::ExcludeSuper); PropIt; ++PropIt)
			{
				const FObjectPropertyBase* ObjectProperty = *PropIt;

				if (ObjectProperty->PropertyClass == nullptr
					|| !ObjectProperty->PropertyClass->IsChildOf(UTexture::StaticClass()))
				{
					continue;
				}

				// A picker is Media-Profile-capable when its editor AllowedClasses list admits a UMediaTexture.
				const FString AllowedClasses = ObjectProperty->GetMetaData(TEXT("AllowedClasses"));
				if (!AllowedClasses.Contains(TEXT("MediaTexture")))
				{
					continue;
				}

				++PickersChecked;

				TestTrue(
					*FString::Printf(
						TEXT("%s exposes Media-capable texture picker '%s' but does not implement ICompositeMediaProfileConsumer. ")
						TEXT("Add ': public ICompositeMediaProfileConsumer' + GetActiveMediaProfileTextures, and call MediaProfileSource::RefreshOpenSources in its lifecycle."),
						*Class->GetName(), *ObjectProperty->GetName()),
					Class->ImplementsInterface(ConsumerInterface));
			}
		}

		// If this ever drops to zero, the detection itself (package filter or AllowedClasses key) has
		// silently broken, which would let the coverage guard pass vacuously.
		TestTrue(TEXT("Expected at least one Media-capable texture picker in the Composite module"), PickersChecked > 0);

		return true;
	}
} // namespace UE::Composite::Tests

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
