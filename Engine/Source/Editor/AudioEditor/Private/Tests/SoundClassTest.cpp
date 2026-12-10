// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "Editor.h"
#include "Factories/SoundClassFactory.h"
#include "Misc/Guid.h"
#include "ObjectTools.h"
#include "ScopedTransaction.h"
#include "Sound/SoundClass.h"
#include "UObject/UnrealType.h"

BEGIN_DEFINE_SPEC(
	FSoundClassSpec,
	TEXT("Audio.Editor.SoundClass"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	TArray<TWeakObjectPtr<USoundClass>> Created;

	USoundClass* NewSoundClass()
	{
		const FString Name = FString::Printf(TEXT("SC_Spec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		USoundClass* SoundClass = Cast<USoundClass>(AssetTools.CreateAsset(Name, TEXT("/Game/SoundClassSpec"), USoundClass::StaticClass(), NewObject<USoundClassFactory>()));
		Created.Add(SoundClass);
		return SoundClass;
	}

	// Matches what Python's set_editor_property or a details panel array edit does. The overrides are protected on
	// USoundClass, so dispatch through UObject.
	void SetChildClassesAsScriptWould(USoundClass* Parent, const TArray<USoundClass*>& NewChildClasses)
	{
		FProperty* ChildClassesProperty = FindFProperty<FProperty>(USoundClass::StaticClass(), GET_MEMBER_NAME_CHECKED(USoundClass, ChildClasses));
		static_cast<UObject*>(Parent)->PreEditChange(ChildClassesProperty);
		Parent->ChildClasses = NewChildClasses;
		FPropertyChangedEvent ChangedEvent(ChildClassesProperty);
		static_cast<UObject*>(Parent)->PostEditChangeProperty(ChangedEvent);
	}

	// Python writes the property directly, with no Modify() of its own.
	void SetParentClassAsScriptWould(USoundClass* Child, USoundClass* NewParent)
	{
		FProperty* ParentClassProperty = FindFProperty<FProperty>(USoundClass::StaticClass(), GET_MEMBER_NAME_CHECKED(USoundClass, ParentClass));
		static_cast<UObject*>(Child)->PreEditChange(ParentClassProperty);
		Child->ParentClass = NewParent;
		FPropertyChangedEvent ChangedEvent(ParentClassProperty);
		static_cast<UObject*>(Child)->PostEditChangeProperty(ChangedEvent);
	}

END_DEFINE_SPEC(FSoundClassSpec)

void FSoundClassSpec::Define()
{
	AfterEach([this]()
	{
		TArray<UObject*> ToDelete;
		for (const TWeakObjectPtr<USoundClass>& SoundClass : Created)
		{
			if (SoundClass.IsValid())
			{
				SoundClass->SetParentClass(nullptr);
				SoundClass->ChildClasses.Reset();
				ToDelete.Add(SoundClass.Get());
			}
		}
		ObjectTools::ForceDeleteObjects(ToDelete, false /* bShowConfirmation */);
		Created.Reset();
	});

	Describe(TEXT("ChildClasses"), [this]()
	{
		It(TEXT("parents every child added in one edit"), [this]()
		{
			USoundClass* Parent = NewSoundClass();
			USoundClass* First = NewSoundClass();
			USoundClass* Second = NewSoundClass();

			SetChildClassesAsScriptWould(Parent, { First, Second });

			TestEqual(TEXT("First's parent"), First->ParentClass.Get(), Parent);
			TestEqual(TEXT("Second's parent"), Second->ParentClass.Get(), Parent);
		});

		It(TEXT("takes added children from their old parent"), [this]()
		{
			USoundClass* OldParent = NewSoundClass();
			USoundClass* NewParent = NewSoundClass();
			USoundClass* First = NewSoundClass();
			USoundClass* Second = NewSoundClass();
			SetChildClassesAsScriptWould(OldParent, { First, Second });

			SetChildClassesAsScriptWould(NewParent, { First, Second });

			TestEqual(TEXT("First's parent"), First->ParentClass.Get(), NewParent);
			TestEqual(TEXT("Second's parent"), Second->ParentClass.Get(), NewParent);
			TestEqual(TEXT("Old parent's child count"), OldParent->ChildClasses.Num(), 0);
		});

		It(TEXT("rejects the whole edit when any added child would make a loop"), [this]()
		{
			USoundClass* Grandparent = NewSoundClass();
			USoundClass* Parent = NewSoundClass();
			USoundClass* Unrelated = NewSoundClass();
			SetChildClassesAsScriptWould(Grandparent, { Parent });

			AddExpectedMessagePlain(TEXT("as it would create a loop"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			SetChildClassesAsScriptWould(Parent, { Unrelated, Grandparent });

			TestEqual(TEXT("Parent's child count"), Parent->ChildClasses.Num(), 0);
			TestNull(TEXT("Unrelated's parent"), Unrelated->ParentClass.Get());
			TestNull(TEXT("Grandparent's parent"), Grandparent->ParentClass.Get());
		});
	});

	Describe(TEXT("ParentClass"), [this]()
	{
		It(TEXT("rejects a parent that is already its child and leaves both classes unchanged"), [this]()
		{
			USoundClass* Parent = NewSoundClass();
			USoundClass* Child = NewSoundClass();
			SetParentClassAsScriptWould(Child, Parent);

			AddExpectedMessagePlain(TEXT("as it would create a loop"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			SetParentClassAsScriptWould(Parent, Child);

			TestNull(TEXT("Parent's parent"), Parent->ParentClass.Get());
			TestEqual(TEXT("Child's children"), Child->ChildClasses.Num(), 0);
			TestEqual(TEXT("Child's parent"), Child->ParentClass.Get(), Parent);
			TestEqual(TEXT("Parent's children"), Parent->ChildClasses, TArray<TObjectPtr<USoundClass>>({ Child }));
		});

		It(TEXT("rejects a parent further down its own tree and keeps the old parent"), [this]()
		{
			USoundClass* OldParent = NewSoundClass();
			USoundClass* Root = NewSoundClass();
			USoundClass* Middle = NewSoundClass();
			USoundClass* Leaf = NewSoundClass();
			SetParentClassAsScriptWould(Root, OldParent);
			SetParentClassAsScriptWould(Middle, Root);
			SetParentClassAsScriptWould(Leaf, Middle);

			AddExpectedMessagePlain(TEXT("as it would create a loop"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			SetParentClassAsScriptWould(Root, Leaf);

			TestEqual(TEXT("Root's parent"), Root->ParentClass.Get(), OldParent);
			TestEqual(TEXT("Leaf's children"), Leaf->ChildClasses.Num(), 0);
		});

		It(TEXT("accepts an unrelated parent for a class above a loop saved before loops were refused"), [this]()
		{
			USoundClass* Top = NewSoundClass();
			USoundClass* LoopA = NewSoundClass();
			USoundClass* LoopB = NewSoundClass();
			USoundClass* NewParent = NewSoundClass();
			Top->ChildClasses = { LoopA };
			LoopA->ChildClasses = { LoopB };
			LoopB->ChildClasses = { LoopA };

			SetParentClassAsScriptWould(Top, NewParent);

			TestEqual(TEXT("Top's parent"), Top->ParentClass.Get(), NewParent);
			LoopB->ChildClasses.Reset();
		});

		It(TEXT("takes the class off its old parent"), [this]()
		{
			USoundClass* OldParent = NewSoundClass();
			USoundClass* NewParent = NewSoundClass();
			USoundClass* Child = NewSoundClass();
			SetParentClassAsScriptWould(Child, OldParent);

			SetParentClassAsScriptWould(Child, NewParent);

			TestFalse(TEXT("Old parent lists the child"), OldParent->ChildClasses.Contains(Child));
			TestTrue(TEXT("New parent lists the child"), NewParent->ChildClasses.Contains(Child));
		});

		It(TEXT("restores each class's own parent when one edit of several is rejected"), [this]()
		{
			USoundClass* FirstParent = NewSoundClass();
			USoundClass* SecondParent = NewSoundClass();
			USoundClass* NextParent = NewSoundClass();
			USoundClass* First = NewSoundClass();
			USoundClass* Second = NewSoundClass();
			USoundClass* FirstChild = NewSoundClass();
			SetParentClassAsScriptWould(First, FirstParent);
			SetParentClassAsScriptWould(Second, SecondParent);
			SetParentClassAsScriptWould(FirstChild, First);

			// A details panel edit of several selected classes runs every PreEditChange before any PostEditChangeProperty.
			FProperty* ParentClassProperty = FindFProperty<FProperty>(USoundClass::StaticClass(), GET_MEMBER_NAME_CHECKED(USoundClass, ParentClass));
			static_cast<UObject*>(First)->PreEditChange(ParentClassProperty);
			static_cast<UObject*>(Second)->PreEditChange(ParentClassProperty);
			First->ParentClass = FirstChild;
			Second->ParentClass = NextParent;
			AddExpectedMessagePlain(TEXT("as it would create a loop"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			FPropertyChangedEvent ChangedEvent(ParentClassProperty);
			static_cast<UObject*>(First)->PostEditChangeProperty(ChangedEvent);
			static_cast<UObject*>(Second)->PostEditChangeProperty(ChangedEvent);

			TestEqual(TEXT("First's parent"), First->ParentClass.Get(), FirstParent);
			TestEqual(TEXT("Second's parent"), Second->ParentClass.Get(), NextParent);
		});

		It(TEXT("rejects itself as its parent"), [this]()
		{
			USoundClass* SoundClass = NewSoundClass();

			AddExpectedMessagePlain(TEXT("as it would create a loop"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			SetParentClassAsScriptWould(SoundClass, SoundClass);

			TestNull(TEXT("Parent"), SoundClass->ParentClass.Get());
			TestEqual(TEXT("Children"), SoundClass->ChildClasses.Num(), 0);
		});
	});

	Describe(TEXT("Undo"), [this]()
	{
		It(TEXT("reverts both sides of a scripted parent change"), [this]()
		{
			USoundClass* Child = NewSoundClass();
			USoundClass* Parent = NewSoundClass();
			{
				const FScopedTransaction Transaction(NSLOCTEXT("SoundClassSpec", "SetParent", "Set Parent"));
				SetParentClassAsScriptWould(Child, Parent);
			}
			TestTrue(TEXT("Parent lists the child"), Parent->ChildClasses.Contains(Child));

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestNull(TEXT("Child's parent after undo"), Child->ParentClass.Get());
			TestFalse(TEXT("Parent lists the child after undo"), Parent->ChildClasses.Contains(Child));
		});

		It(TEXT("reverts both sides of a scripted child list change"), [this]()
		{
			USoundClass* Child = NewSoundClass();
			USoundClass* Parent = NewSoundClass();
			{
				const FScopedTransaction Transaction(NSLOCTEXT("SoundClassSpec", "SetChildren", "Set Children"));
				SetChildClassesAsScriptWould(Parent, { Child });
			}
			TestEqual(TEXT("Child's parent"), Child->ParentClass.Get(), Parent);

			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			TestNull(TEXT("Child's parent after undo"), Child->ParentClass.Get());
			TestFalse(TEXT("Parent lists the child after undo"), Parent->ChildClasses.Contains(Child));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
