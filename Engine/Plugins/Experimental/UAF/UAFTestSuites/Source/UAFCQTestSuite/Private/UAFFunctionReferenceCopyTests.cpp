// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"
#include "FunctionReferenceTestTypes.h"
#include "CQTest.h"

#include "AnimNextFunctionReference.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "BindingPropertyUtils.h"
#include "Chooser.h"
#include "BindableValue/UAFFunctionCall.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UObjectGlobals.h"
#include "UncookedOnlyUtils.h"

// Function references after a copy: the on-load re-stamp of chooser tables (UE-399569 on the chooser path) and the repair of a
// reference whose owner was re-pointed to a copy while its Guid still names the source function.

namespace UE::UAF::Tests::FunctionReferenceCopy
{
	UUAFSystem* CreateAssetWithParameterlessFunction(const FString& InFunctionName)
	{
		UUAFSystem* Asset = CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
		URigVMLibraryNode* FunctionNode = UAFTestsUtilities::AddFunctionNode(Asset, InFunctionName);
		UAFTestsUtilities::AddPin(Asset, FunctionNode, ERigVMPinDirection::Output, TEXT("ReturnValue"), TEXT("float"), NAME_None, TEXT("42.0"));

		// Public, so the function gets a header with an identity and a variant Guid, then compiled so the store holds it.
		UUAFTestBlueprintLibrary::MarkFunctionAsPublic(Asset, FName(InFunctionName));
		UUAFRigVMAssetLibrary::RecompileVM(Asset);
		return Asset;
	}

	FRigVMGraphFunctionHeader ResolveHeaderByName(FName InFunctionName, const UUAFRigVMAsset* InAsset)
	{
		const FAnimNextFunctionReference NameReference = FAnimNextFunctionReference::FromEventName(UE::UAF::UncookedOnly::FUtils::MakeFunctionWrapperEventFName(InFunctionName), InAsset);
		return UE::UAF::UncookedOnly::FUtils::ResolveFunctionHeader(NameReference);
	}

	/** A reference stamped with the legacy variant Guid, as FromHeader did before UE-387884 was fixed. */
	FAnimNextFunctionReference MakeStaleVariantGuidReference(const FRigVMGraphFunctionHeader& InHeader, const UUAFRigVMAsset* InAsset)
	{
		FRigVMGraphFunctionHeader StaleHeader = InHeader;
		StaleHeader.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), InHeader.Variant.Guid);
		return FAnimNextFunctionReference::FromHeader(StaleHeader, InAsset);
	}
}

TEST_CLASS(FUAFFunctionReferenceCopyTests, "Animation.UAF.Functional")
{
	// An asset in a non-transient package, which asset registry queries see
	UUAFTestCreateObjectOnTagQueryAsset* TagQueryAsset = nullptr;

	AFTER_EACH()
	{
		if (TagQueryAsset != nullptr)
		{
			TagQueryAsset->ClearFlags(RF_Public | RF_Standalone);
			TagQueryAsset->MarkAsGarbage();
			TagQueryAsset = nullptr;
		}
	}

	// Chooser counterpart of UE-399569: a nested chooser table holds an ownerless reference, which resolves through the asset
	// registry; the query runs GetAssetRegistryTags on in-memory assets, and one of them creates a UObject there. The chooser
	// module's on-load re-stamp must have finished gathering the nested tables before it re-stamps the first one.
	TEST_METHOD(ChooserReStampOnLoad_NestedTableOwnerlessReference_AssetRegistryQueryCreatesObject_DoesNotCrash)
	{
		TestCommandBuilder
			.Do(TEXT("Re-stamping a nested chooser table tolerates an asset registry query that creates a UObject"), [&]()
			{

				UUAFSystem* Asset = UE::UAF::Tests::FunctionReferenceCopy::CreateAssetWithParameterlessFunction(TEXT("GetFloat"));
				ASSERT_THAT(IsNotNull(Asset));
				const FRigVMGraphFunctionHeader Header = UE::UAF::Tests::FunctionReferenceCopy::ResolveHeaderByName(TEXT("GetFloat"), Asset);
				ASSERT_THAT(IsTrue(Header.IsValid()));

				UChooserTable* ChooserTable = NewObject<UChooserTable>(GetTransientPackage());
				UChooserTable* NestedTable = NewObject<UChooserTable>(ChooserTable);
				FUAFTestFunctionReferenceCarrier Carrier;
				Carrier.Reference = UE::UAF::Tests::FunctionReferenceCopy::MakeStaleVariantGuidReference(Header, nullptr);
				ASSERT_THAT(IsFalse(Carrier.Reference.IsNone()));
				NestedTable->ResultsStructs.Add(FInstancedStruct::Make(Carrier));

				// The asset registry only queries the tags of public objects that live in a non-transient package
				UPackage* TagQueryPackage = CreatePackage(TEXT("/Temp/UAFTests/ChooserReStampTagQueryAsset"));
				TagQueryAsset = NewObject<UUAFTestCreateObjectOnTagQueryAsset>(TagQueryPackage, NAME_None, RF_Public | RF_Standalone);
				ASSERT_THAT(IsTrue(TagQueryAsset->IsAsset()));

				// What the engine broadcasts when the chooser table finishes loading; the UAFChooserUncookedOnly module listens.
				FCoreUObjectDelegates::OnAssetLoaded.Broadcast(ChooserTable);

				ASSERT_THAT(IsTrue(TagQueryAsset->NumObjectsCreated > 0));
			});
	}

	// After an Advanced Copy, a binding's owner points at the copied asset but its Guid still names the source function, which the
	// copy never had. The on-load re-stamp re-aims it onto the owner's same-named function.
	TEST_METHOD(ReStampStaleFunctionReferences_OwnerHasNoSuchGuid_RepairsByName)
	{
		TestCommandBuilder
			.Do(TEXT("A reference whose owner has no function with its Guid is re-aimed by name"), [&]()
			{

				UUAFSystem* Asset = UE::UAF::Tests::FunctionReferenceCopy::CreateAssetWithParameterlessFunction(TEXT("GetFloat"));
				ASSERT_THAT(IsNotNull(Asset));
				const FRigVMGraphFunctionHeader Header = UE::UAF::Tests::FunctionReferenceCopy::ResolveHeaderByName(TEXT("GetFloat"), Asset);
				ASSERT_THAT(IsTrue(Header.IsValid()));

				// The source's identity: same name, Guids this asset has never seen
				FRigVMGraphFunctionHeader SourceHeader = Header;
				SourceHeader.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), FGuid::NewGuid());
				SourceHeader.Variant.Guid = FGuid::NewGuid();

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Function;
				Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromHeader(SourceHeader, Asset));
				ASSERT_THAT(IsFalse(UE::UAF::UncookedOnly::FUtils::ResolveFunctionHeader(Binding.FunctionCall.GetFunction()).IsValid()));

				const int32 NumChanged = UE::UAF::UncookedOnly::BindingPropertyUtils::ReStampStaleFunctionReferences(FUAFPropertyBinding::StaticStruct(), &Binding);
				ASSERT_THAT(AreEqual(1, NumChanged));
				ASSERT_THAT(AreEqual(Header.LibraryPointer.GetGuid(), Binding.FunctionCall.GetFunction().GetFunctionGuid()));
				ASSERT_THAT(IsTrue(UE::UAF::UncookedOnly::FUtils::ResolveFunctionHeader(Binding.FunctionCall.GetFunction()).IsValid()));
			});
	}

	// A reference that already resolves on its owner is left alone, so the repair is idempotent and never retargets a good reference.
	TEST_METHOD(ReStampStaleFunctionReferences_OwnerResolvesGuid_IsUntouched)
	{
		TestCommandBuilder
			.Do(TEXT("A reference that resolves on its owner is not changed"), [&]()
			{

				UUAFSystem* Asset = UE::UAF::Tests::FunctionReferenceCopy::CreateAssetWithParameterlessFunction(TEXT("GetFloat"));
				ASSERT_THAT(IsNotNull(Asset));
				const FRigVMGraphFunctionHeader Header = UE::UAF::Tests::FunctionReferenceCopy::ResolveHeaderByName(TEXT("GetFloat"), Asset);
				ASSERT_THAT(IsTrue(Header.IsValid()));

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Function;
				Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromHeader(Header, Asset));

				const int32 NumChanged = UE::UAF::UncookedOnly::BindingPropertyUtils::ReStampStaleFunctionReferences(FUAFPropertyBinding::StaticStruct(), &Binding);
				ASSERT_THAT(AreEqual(0, NumChanged));
				ASSERT_THAT(AreEqual(Header.LibraryPointer.GetGuid(), Binding.FunctionCall.GetFunction().GetFunctionGuid()));
			});
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
