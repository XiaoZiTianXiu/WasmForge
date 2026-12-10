// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "CQTest.h"

#include "AnimNextRigVMAssetEditorData.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "BindingPropertyUtils.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMPin.h"
#include "RigVMModel/Nodes/RigVMLibraryNode.h"
#include "ObjectTools.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "UAF/AbstractSkeleton/LabelReference.h"
#include "UObject/UObjectGlobals.h"
#include "UncookedOnlyUtils.h"

// Label references after an Advanced Copy: the copied collection has new label Guids, and every reference the copy re-pointed to
// it still carries the source collection's Guid until it is translated by label name through the source.

namespace UE::UAF::Tests::LabelReferenceCopy
{
	UAbstractSkeletonLabelCollection* CreateCollection(std::initializer_list<const TCHAR*> InLabelNames)
	{
		UAbstractSkeletonLabelCollection* Collection = NewObject<UAbstractSkeletonLabelCollection>(GetTransientPackage());
		for (const TCHAR* LabelName : InLabelNames)
		{
			Collection->AddLabel(FName(LabelName), FTransformAnimationAttribute::StaticStruct());
		}
		return Collection;
	}

	FUAFLabelGuid FindGuid(const UAbstractSkeletonLabelCollection* InCollection, FName InLabelName)
	{
		for (const FUAFLabel& Label : InCollection->GetLabels())
		{
			if (Label.Label == InLabelName)
			{
				return Label.Guid;
			}
		}
		return FUAFLabelGuid();
	}
}

TEST_CLASS(FUAFLabelReferenceCopyTests, "Animation.UAF.Functional")
{
	// A reference to a copied collection with a source Guid is re-pointed to the copy's Guid of the same-named label.
	TEST_METHOD(TranslateReference_SourceGuidOnCopy_BecomesCopyGuid)
	{
		TestCommandBuilder
			.Do(TEXT("A label reference carrying a source Guid is translated by name onto the duplicate"), [&]()
			{
				using namespace UE::UAF::Tests::LabelReferenceCopy;
				using namespace UE::UAF::UncookedOnly;

				UAbstractSkeletonLabelCollection* Source = CreateCollection({ TEXT("Head"), TEXT("Hand") });
				UAbstractSkeletonLabelCollection* Copy = DuplicateObject(Source, GetTransientPackage());
				ASSERT_THAT(IsNotNull(Copy));
				ASSERT_THAT(AreEqual(2, Copy->GetLabels().Num()));
				ASSERT_THAT(IsFalse(FindGuid(Source, TEXT("Hand")) == FindGuid(Copy, TEXT("Hand"))));

				BindingPropertyUtils::FLabelCollectionSources Sources;
				Sources.Add(Copy, Source);

				FUAFLabelReference Reference(Copy, FindGuid(Source, TEXT("Hand")));
				ASSERT_THAT(IsTrue(BindingPropertyUtils::TranslateLabelReferenceFromDuplicateSource(Reference, Sources)));
				ASSERT_THAT(IsTrue(Reference.LabelGuid == FindGuid(Copy, TEXT("Hand"))));

				// Already the copy's Guid: the source has no such label, nothing to do
				ASSERT_THAT(IsFalse(BindingPropertyUtils::TranslateLabelReferenceFromDuplicateSource(Reference, Sources)));
				ASSERT_THAT(IsTrue(Reference.LabelGuid == FindGuid(Copy, TEXT("Hand"))));

				// A collection that was not copied is left alone
				FUAFLabelReference SourceReference(Source, FindGuid(Source, TEXT("Head")));
				ASSERT_THAT(IsFalse(BindingPropertyUtils::TranslateLabelReferenceFromDuplicateSource(SourceReference, Sources)));
				ASSERT_THAT(IsTrue(SourceReference.LabelGuid == FindGuid(Source, TEXT("Head"))));
			});
	}

	// What the copy does to a binding asset: duplicate it, consolidate its references to the source collection onto the copy, then
	// fix the copied bindings from the source -> copy map before the save.
	TEST_METHOD(CopiedBinding_RedirectedToDuplicate_KeepsBindingsOnCopiedGuids)
	{
		TestCommandBuilder
			.Do(TEXT("A copied binding keeps its bindings and gets the duplicated collection's Guids"), [&]()
			{
				using namespace UE::UAF::Tests::LabelReferenceCopy;
				using namespace UE::UAF::UncookedOnly;

				UAbstractSkeletonLabelCollection* Source = CreateCollection({ TEXT("Head"), TEXT("Hand") });
				UAbstractSkeletonLabelBinding* Binding = NewObject<UAbstractSkeletonLabelBinding>(GetTransientPackage());
				ASSERT_THAT(IsTrue(Binding->AddLabelCollection(Source)));
				for (const FUAFLabel& Label : Source->GetLabels())
				{
					ASSERT_THAT(IsTrue(Binding->BindAttribute(FUAFLabelReference(Source, Label.Guid), Label.Label)));
				}
				ASSERT_THAT(AreEqual(2, Binding->GetLabelBindings().Num()));

				UAbstractSkeletonLabelCollection* Copy = DuplicateObject(Source, GetTransientPackage());
				UAbstractSkeletonLabelBinding* CopiedBinding = DuplicateObject(Binding, GetTransientPackage());
				ASSERT_THAT(IsNotNull(Copy));
				ASSERT_THAT(IsNotNull(CopiedBinding));

				// The engine's reference consolidation, as the copy runs it on the copied objects
				TArray<UObject*> ObjectsToReplace = { Source };
				TSet<UObject*> ObjectsToReplaceWithin = { CopiedBinding };
				ObjectTools::ForceReplaceReferences(Copy, ObjectsToReplace, ObjectsToReplaceWithin);

				// A redirect is not an edit: the bindings survive, still with the source's Guids
				ASSERT_THAT(AreEqual(2, CopiedBinding->GetLabelBindings().Num()));
				ASSERT_THAT(IsTrue(CopiedBinding->GetLabelBindings()[0].Label.LabelCollection == Copy));
				ASSERT_THAT(IsTrue(CopiedBinding->GetLabelBindings()[0].Label.LabelGuid == Source->GetLabels()[0].Guid));

				// What the engine hands the module before the save
				TArray<TMap<TSoftObjectPtr<UObject>, TSoftObjectPtr<UObject>>> DuplicatedObjects;
				DuplicatedObjects.AddDefaulted_GetRef().Add(Source, Copy);
				DuplicatedObjects.AddDefaulted_GetRef().Add(Binding, CopiedBinding);
				ASSERT_THAT(AreEqual(2, BindingPropertyUtils::RemapLabelBindingsToDuplicatedCollections(DuplicatedObjects)));

				ASSERT_THAT(AreEqual(2, CopiedBinding->GetLabelBindings().Num()));
				for (const FAbstractSkeleton_LabelBinding& LabelBinding : CopiedBinding->GetLabelBindings())
				{
					ASSERT_THAT(IsTrue(LabelBinding.Label.LabelCollection == Copy));
					ASSERT_THAT(AreEqual(LabelBinding.AttributeName, Copy->FindLabelName(LabelBinding.Label.LabelGuid)));
				}

				// The source binding is untouched
				ASSERT_THAT(IsTrue(Binding->GetLabelBindings()[0].Label.LabelCollection == Source));
				ASSERT_THAT(AreEqual(0, BindingPropertyUtils::RemapLabelBindingsToDuplicatedCollections(DuplicatedObjects)));
			});
	}

	// A graph pin whose default names the copied collection with a source Guid is rewritten to the copy's Guid.
	TEST_METHOD(PinDefaultRedirectedToDuplicate_IsRemappedToCopiedGuid)
	{
		TestCommandBuilder
			.Do(TEXT("A label reference pin default is remapped onto the duplicated collection's Guid"), [&]()
			{
				using namespace UE::UAF::Tests::LabelReferenceCopy;

				UAbstractSkeletonLabelCollection* Source = CreateCollection({ TEXT("Head") });
				UAbstractSkeletonLabelCollection* Copy = DuplicateObject(Source, GetTransientPackage());
				ASSERT_THAT(IsNotNull(Copy));
				const FString SourceGuid = Source->GetLabels()[0].Guid.Guid.ToString();
				const FString CopyGuid = Copy->GetLabels()[0].Guid.Guid.ToString();

				UUAFSystem* Asset = CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
				URigVMLibraryNode* FunctionNode = UAFTestsUtilities::AddFunctionNode(Asset, TEXT("UsesLabel"));
				ASSERT_THAT(IsNotNull(FunctionNode));

				// As the copy leaves it: the collection already re-pointed, the Guid still the source's
				FUAFLabelReference StaleReference(Copy, Source->GetLabels()[0].Guid);
				FString StaleDefaultValue;
				FUAFLabelReference::StaticStruct()->ExportText(StaleDefaultValue, &StaleReference, &StaleReference, nullptr, PPF_SerializedAsImportText, nullptr);

				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddPin(Asset, FunctionNode, ERigVMPinDirection::Input, TEXT("Label"), TEXT("FUAFLabelReference"), TEXT("/Script/UAF.UAFLabelReference"), StaleDefaultValue)));
				URigVMPin* LibraryPin = FunctionNode->FindPin(TEXT("Label"));
				ASSERT_THAT(IsNotNull(LibraryPin));
				ASSERT_THAT(IsTrue(LibraryPin->GetDefaultValue().Contains(SourceGuid)));

				// The hook the copy calls on every copied asset once the whole batch is duplicated, with the batch's redirects
				TMap<FSoftObjectPath, FSoftObjectPath> Redirects;
				Redirects.Add(FSoftObjectPath(Source), FSoftObjectPath(Copy));
				IRigVMClientHost* Host = CastChecked<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(Asset));
				Host->OnAdvancedCopyComplete(Redirects);
				const FString RemappedDefaultValue = LibraryPin->GetDefaultValue();
				ASSERT_THAT(IsTrue(RemappedDefaultValue.Contains(CopyGuid)));
				ASSERT_THAT(IsFalse(RemappedDefaultValue.Contains(SourceGuid)));

				// Idempotent: the copy's own Guid is not one of the source's
				Host->OnAdvancedCopyComplete(Redirects);
				ASSERT_THAT(AreEqual(RemappedDefaultValue, LibraryPin->GetDefaultValue()));
			});
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
