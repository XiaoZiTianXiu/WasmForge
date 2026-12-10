// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"

#include "AnimNextRigVMAsset.h"
#include "AssetRegistry/AssetData.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Internationalization/Text.h"
#include "Layers/UAFLayer.h"
#include "Layers/UAFLayerAssetProvider.h"
#include "Layers/UAFMontageProvider.h"
#include "LayeringUncookedOnlyTypes.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "StructUtils/InstancedStruct.h"
#include "UAFLayerStack.h"
#include "UAFLayerStack_EditorData.h"
#include "UAFLayerStackFactory.h"
#include "UAFTestsUtilities.h"
#include "UncookedOnlyUtils.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::UAF::Tests
{

// Edits the layer stack widgets make to a layer have to be complete undo steps: the properties live on the layer,
// while the transaction is opened elsewhere (the editor data, or a provider struct inside the layer).
// The assertions look at the top of the undo buffer and at the package dirty flag rather than counting the buffer,
// because the buffer trims its oldest entries at its memory cap and drops transactions that recorded no change.
// Editor only: a commandlet has a GEditor but no transaction buffer.
TEST_CLASS_WITH_FLAGS(FUAFLayerStateUndoTests, "Animation.UAF.Layering", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
{
	TStrongObjectPtr<UUAFLayerStack> LayerStack;
	UUAFLayerStack_EditorData* EditorData = nullptr;
	UUAFLayer* Layer = nullptr;
	UPackage* Package = nullptr;

	BEFORE_EACH()
	{
		ASSERT_THAT(IsNotNull(GEditor));
		ASSERT_THAT(IsNotNull(GEditor->Trans));

		LayerStack = TStrongObjectPtr<UUAFLayerStack>(Cast<UUAFLayerStack>(UAFTestsUtilities::CreateFactoryObject(
			NewObject<UUAFLayerStackFactory>(GetTransientPackage()), UUAFLayerStack::StaticClass(),
			*FString::Printf(TEXT("LayerStateUndoTest_%s"), *FGuid::NewGuid().ToString()))));
		ASSERT_THAT(IsTrue(LayerStack.IsValid()));
		Package = LayerStack->GetOutermost();
		ASSERT_THAT(IsNotNull(Package));

		EditorData = Cast<UUAFLayerStack_EditorData>(UncookedOnly::FUtils::GetEditorData(LayerStack.Get()));
		ASSERT_THAT(IsNotNull(EditorData));

		Layer = EditorData->AddDefaultAssetBasedLayer(FAssetData());
		ASSERT_THAT(IsNotNull(Layer));
		ASSERT_THAT(IsTrue(Layer->GetLayerState() == EUAFLayerState::Enabled));

		Package->SetDirtyFlag(false);
	}

	AFTER_EACH()
	{
		// Runs even when BEFORE_EACH failed its GEditor assertion
		if (GEditor != nullptr && GEditor->Trans != nullptr)
		{
			// Resets the whole editor undo buffer, which costs an interactive session its history: the transactions
			// recorded here root the test asset, and the buffer cannot drop the entries of one object
			GEditor->ResetTransaction(FText::FromString(TEXT("UAF layer state undo test")));
		}

		// The factory makes the asset standalone, which would keep it alive for the rest of the session
		if (LayerStack.IsValid())
		{
			LayerStack->ClearFlags(RF_Standalone);
		}
		Package = nullptr;
		Layer = nullptr;
		EditorData = nullptr;
		LayerStack.Reset();
	}

	FString TopTransactionTitle() const
	{
		const int32 QueueLength = GEditor->Trans->GetQueueLength();
		const FTransaction* Transaction = QueueLength > 0 ? GEditor->Trans->GetTransaction(QueueLength - 1) : nullptr;
		// The source string, so the assertions hold under a culture that translates the titles
		return Transaction != nullptr ? FTextInspector::GetSourceStringRef(Transaction->GetTitle()) : FString();
	}

	// Right-click > Disable Layer, Ctrl+Z
	TEST_METHOD(SetLayerState_UndoRestoresThePreviousState)
	{
		EditorData->SetLayerState(Layer, EUAFLayerState::Disabled);
		ASSERT_THAT(IsTrue(Layer->GetLayerState() == EUAFLayerState::Disabled));
		ASSERT_THAT(AreEqual(FString(TEXT("Set Layer State")), TopTransactionTitle(), TEXT("Disabling a layer is one undo step")));
		ASSERT_THAT(IsTrue(Package->IsDirty()));

		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(IsTrue(Layer->GetLayerState() == EUAFLayerState::Enabled, TEXT("Undo must re-enable the layer")));

		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(IsTrue(Layer->GetLayerState() == EUAFLayerState::Disabled, TEXT("Redo must disable the layer again")));
	}

	// The eye icon on the layer row
	TEST_METHOD(TogglePreviewVisibility_IsOneUndoStep)
	{
		Layer->TogglePreviewVisibility();
		ASSERT_THAT(IsTrue(Layer->GetLayerState() == EUAFLayerState::PreviewDisabled));
		ASSERT_THAT(AreEqual(FString(TEXT("Toggle Layer Preview Visibility")), TopTransactionTitle(), TEXT("Toggling the preview visibility is one undo step")));
		ASSERT_THAT(IsTrue(Package->IsDirty(), TEXT("The toggle edits a saved property")));

		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(IsTrue(Layer->GetLayerState() == EUAFLayerState::Enabled, TEXT("Undo must restore the preview visibility")));

		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(IsTrue(Layer->GetLayerState() == EUAFLayerState::PreviewDisabled, TEXT("Redo must hide the layer from the preview again")));

		Layer->TogglePreviewVisibility();
		ASSERT_THAT(IsTrue(Layer->GetLayerState() == EUAFLayerState::Enabled, TEXT("A second toggle shows the layer in the preview again")));
	}

	// The eye icon does nothing on a disabled layer, so it must not dirty the asset or add an undo entry either
	TEST_METHOD(TogglePreviewVisibility_OnDisabledLayer_IsNotAnEdit)
	{
		EditorData->SetLayerState(Layer, EUAFLayerState::Disabled);
		Package->SetDirtyFlag(false);

		Layer->TogglePreviewVisibility();
		ASSERT_THAT(IsTrue(Layer->GetLayerState() == EUAFLayerState::Disabled));
		ASSERT_THAT(IsFalse(Package->IsDirty()));
		ASSERT_THAT(AreEqual(FString(TEXT("Set Layer State")), TopTransactionTitle()));

		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(IsTrue(Layer->GetLayerState() == EUAFLayerState::Enabled, TEXT("The first undo must reach the Disable Layer step")));
	}

	// Every layer stack editor data listens to the undo buffer, so an undo must only reach the asset it edited
	TEST_METHOD(Undo_OnlyNotifiesTheEditedLayerStack)
	{
		const TStrongObjectPtr<UUAFLayerStack> OtherLayerStack(Cast<UUAFLayerStack>(UAFTestsUtilities::CreateFactoryObject(
			NewObject<UUAFLayerStackFactory>(GetTransientPackage()), UUAFLayerStack::StaticClass(),
			*FString::Printf(TEXT("LayerStateUndoTestOther_%s"), *FGuid::NewGuid().ToString()))));
		ASSERT_THAT(IsTrue(OtherLayerStack.IsValid()));
		OtherLayerStack->ClearFlags(RF_Standalone);
		UUAFLayerStack_EditorData* OtherEditorData = Cast<UUAFLayerStack_EditorData>(UncookedOnly::FUtils::GetEditorData(OtherLayerStack.Get()));
		ASSERT_THAT(IsNotNull(OtherEditorData));

		EditorData->SetLayerState(Layer, EUAFLayerState::Disabled);

		int32 LayoutChanges = 0;
		int32 OtherLayoutChanges = 0;
		const FDelegateHandle Handle = EditorData->OnLayerLayoutChanged.AddLambda([&LayoutChanges]() { ++LayoutChanges; });
		const FDelegateHandle OtherHandle = OtherEditorData->OnLayerLayoutChanged.AddLambda([&OtherLayoutChanges]() { ++OtherLayoutChanges; });
		ON_SCOPE_EXIT
		{
			EditorData->OnLayerLayoutChanged.Remove(Handle);
			OtherEditorData->OnLayerLayoutChanged.Remove(OtherHandle);
		};

		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(AreEqual(1, LayoutChanges, TEXT("Undo refreshes the layer stack it edited")));
		ASSERT_THAT(AreEqual(0, OtherLayoutChanges, TEXT("Undo must not reach a layer stack it did not edit")));
	}

	// Enter in the slot name box of a montage layer, Ctrl+Z
	TEST_METHOD(SetSlotName_UndoRestoresThePreviousName)
	{
		Layer->SetLayerContentProvider(TInstancedStruct<FUAFMontageProvider>::Make());
		Package->SetDirtyFlag(false);

		// The compiled Montage Slot node carries the name, so the edit has to start a compile job for the asset
		int32 CompileJobs = 0;
		const FDelegateHandle CompileJobHandle = UUAFRigVMAsset::OnCompileJobStarted().AddLambda([this, &CompileJobs](UUAFRigVMAsset* InAsset)
		{
			if (InAsset == LayerStack.Get())
			{
				++CompileJobs;
			}
		});
		ON_SCOPE_EXIT
		{
			UUAFRigVMAsset::OnCompileJobStarted().Remove(CompileJobHandle);
		};

		ASSERT_THAT(IsTrue(FUAFMontageProvider::SetSlotName(Layer, TEXT("UpperBody"))));
		ASSERT_THAT(IsTrue(FUAFMontageProvider::GetSlotName(Layer) == FName(TEXT("UpperBody"))));
		ASSERT_THAT(AreEqual(1, CompileJobs, TEXT("The edit notifies the layer stack, which starts one compile job")));
		ASSERT_THAT(AreEqual(FString(TEXT("Set Montage Slot Name")), TopTransactionTitle(), TEXT("Renaming the slot is one undo step")));
		ASSERT_THAT(IsTrue(Package->IsDirty()));

		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(IsTrue(FUAFMontageProvider::GetSlotName(Layer).IsNone(), TEXT("Undo must restore the previous slot name")));

		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(IsTrue(FUAFMontageProvider::GetSlotName(Layer) == FName(TEXT("UpperBody")), TEXT("Redo must apply the new slot name again")));
	}

	// The text box also commits when it loses focus without an edit
	TEST_METHOD(SetSlotName_SameName_IsNotAnEdit)
	{
		Layer->SetLayerContentProvider(TInstancedStruct<FUAFMontageProvider>::Make());
		ASSERT_THAT(IsTrue(FUAFMontageProvider::SetSlotName(Layer, TEXT("UpperBody"))));
		Package->SetDirtyFlag(false);

		ASSERT_THAT(IsFalse(FUAFMontageProvider::SetSlotName(Layer, TEXT("UpperBody"))));
		ASSERT_THAT(IsFalse(FUAFMontageProvider::SetSlotName(Layer, TEXT("upperbody")), TEXT("Slot names match case-insensitively, and a casing-only write would record no undo step")));
		ASSERT_THAT(IsFalse(Package->IsDirty()));
		ASSERT_THAT(AreEqual(FString(TEXT("Set Montage Slot Name")), TopTransactionTitle(), TEXT("No second undo entry")));

		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(IsTrue(FUAFMontageProvider::GetSlotName(Layer).IsNone(), TEXT("The first undo must reach the rename")));
	}

	// A commit from a montage row that is still on screen after the layer switched to another content provider
	TEST_METHOD(SetSlotName_AfterContentProviderChange_IsIgnored)
	{
		Layer->SetLayerContentProvider(TInstancedStruct<FUAFMontageProvider>::Make());
		Layer->SetLayerContentProvider(TInstancedStruct<FUAFLayerAssetProvider>::Make());
		Package->SetDirtyFlag(false);
		const FString TitleBefore = TopTransactionTitle();

		ASSERT_THAT(IsFalse(FUAFMontageProvider::SetSlotName(Layer, TEXT("UpperBody"))));
		ASSERT_THAT(IsTrue(FUAFMontageProvider::GetSlotName(Layer).IsNone()));
		ASSERT_THAT(IsFalse(Package->IsDirty()));
		ASSERT_THAT(AreEqual(TitleBefore, TopTransactionTitle()));
		ASSERT_THAT(IsNotNull(Layer->GetLayerContentProvider().GetPtr<FUAFLayerAssetProvider>(), TEXT("The asset provider must be untouched")));
	}

	// A commit from a montage row whose layer left the stack while the text box had focus
	TEST_METHOD(SetSlotName_OnRemovedLayer_IsIgnored)
	{
		Layer->SetLayerContentProvider(TInstancedStruct<FUAFMontageProvider>::Make());
		EditorData->RemoveLayer(Layer);
		Package->SetDirtyFlag(false);
		const FString TitleBefore = TopTransactionTitle();

		// The undo buffer keeps the removed layer alive
		ASSERT_THAT(IsFalse(FUAFMontageProvider::SetSlotName(Layer, TEXT("UpperBody"))));
		ASSERT_THAT(IsTrue(FUAFMontageProvider::GetSlotName(Layer).IsNone()));
		ASSERT_THAT(IsFalse(Package->IsDirty()));
		ASSERT_THAT(AreEqual(TitleBefore, TopTransactionTitle()));
	}
};

} // namespace UE::UAF::Tests

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
