// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/AnimGenOfflineMovementSourceTest.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflineGeneratorSectionDetails.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineVersion.h"
#include "Editor.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Editor/TransBuffer.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineRegistry.h"
#include "Misc/ScopeExit.h"
#include "Templates/UnrealTemplate.h"
#include "AnimGenOfflineGeneratorTrackEditor.h"
#include "IDetailsView.h"
#include "IDetailTreeNode.h"
#include "Internationalization/Text.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Misc/AutomationTest.h"
#include "Serialization/CustomVersion.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineMovementSourceSerializationTest, "Animation.AnimGenOffline.Core.MovementSource.Serialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineMovementSourceSerializationTest::RunTest(const FString& Parameters)
{
	UClass* GeneratorClass = UAnimGenOfflineMovementSourceTestGenerator::StaticClass();
	const TStrongObjectPtr<UAnimGenOfflinePoseGenerator> Source(NewObject<UAnimGenOfflinePoseGenerator>(GetTransientPackage(), GeneratorClass));
	const TStrongObjectPtr<UAnimGenOfflinePoseGenerator> Restored(NewObject<UAnimGenOfflinePoseGenerator>(GetTransientPackage(), GeneratorClass));
	if (!Source.Get() || !Restored.Get())
	{
		return false;
	}
	TestEqual(TEXT("New generators preserve the Sequencer default"), Source->GetMovementSource(), EAnimGenOfflineMovementSource::Sequencer);
	for (const EAnimGenOfflineMovementSource MovementSource : {EAnimGenOfflineMovementSource::GeneratedAnimation, EAnimGenOfflineMovementSource::Sequencer})
	{
		Source->SetMovementSource(MovementSource);
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes, true);
		FObjectAndNameAsStringProxyArchive Save(Writer, false);
		Save.ArNoDelta = true;
		Source->Serialize(Save);
		Restored->SetMovementSource(MovementSource == EAnimGenOfflineMovementSource::Sequencer
			? EAnimGenOfflineMovementSource::GeneratedAnimation : EAnimGenOfflineMovementSource::Sequencer);
		FMemoryReader Reader(Bytes, true);
		FObjectAndNameAsStringProxyArchive Load(Reader, false);
		Load.SetCustomVersion(UE::AnimGenOffline::FAnimGenOfflineVersion::GUID, UE::AnimGenOffline::FAnimGenOfflineVersion::LatestVersion, FName("Dev-AnimGenOffline"));
		Restored->Serialize(Load);
		TestFalse(TEXT("Movement source serialization loads without errors"), Load.IsError());
		TestEqual(TEXT("Serialization preserves the selected movement source"), Restored->GetMovementSource(), MovementSource);
		const TStrongObjectPtr<UAnimGenOfflinePoseGenerator> Duplicate(DuplicateObject<UAnimGenOfflinePoseGenerator>(Source.Get(), GetTransientPackage()));
		const TStrongObjectPtr<UAnimGenOfflinePoseGenerator> PIEDuplicate(Cast<UAnimGenOfflinePoseGenerator>(StaticDuplicateObject(
			Source.Get(), GetTransientPackage(), NAME_None, RF_AllFlags, GeneratorClass, EDuplicateMode::PIE)));
		if (!Duplicate.Get() || !PIEDuplicate.Get())
		{
			AddError(TEXT("Movement source duplication requires valid copies"));
			return false;
		}
		TestEqual(TEXT("Duplication preserves movement source"), Duplicate->GetMovementSource(), MovementSource);
		TestEqual(TEXT("PIE duplication preserves movement source"), PIEDuplicate->GetMovementSource(), MovementSource);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineMovementSourcePropertyTest, "Animation.AnimGenOffline.Core.MovementSource.PropertyAndUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineMovementSourcePropertyTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	if (!GEditor)
	{
		AddError(TEXT("An editor is required for undo"));
		return false;
	}
	if (GUndo != nullptr || GEditor->IsTransactionActive())
	{
		AddError(TEXT("The property test requires no active editor transaction"));
		return false;
	}
	const TStrongObjectPtr<UTransBuffer> TestTransactions(NewObject<UTransBuffer>());
	UTransBuffer* TransactionBuffer = TestTransactions.Get();
	if (TransactionBuffer == nullptr)
	{
		AddError(TEXT("The property test requires an isolated transaction buffer"));
		return false;
	}
	TransactionBuffer->Initialize(1024 * 1024);
	TGuardValue<decltype(GEditor->Trans)> TransactionGuard(GEditor->Trans, TransactionBuffer);
	UClass* GeneratorClass = UAnimGenOfflineMovementSourceTestGenerator::StaticClass();
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section(NewObject<UAnimGenOfflineGeneratorSection>(GetTransientPackage(), NAME_None, RF_Transactional));
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> OtherSection(NewObject<UAnimGenOfflineGeneratorSection>(GetTransientPackage(), NAME_None, RF_Transactional));
	if (!Section.Get() || !OtherSection.Get())
	{
		AddError(TEXT("Section allocation failed"));
		return false;
	}
	UAnimGenOfflinePoseGenerator* Generator = NewObject<UAnimGenOfflinePoseGenerator>(Section.Get(), GeneratorClass);
	UAnimGenOfflinePoseGenerator* OtherGenerator = NewObject<UAnimGenOfflinePoseGenerator>(OtherSection.Get(), GeneratorClass);
	if (!Generator || !OtherGenerator)
	{
		AddError(TEXT("Generator allocation failed"));
		return false;
	}
	FAnimGenOfflineRegistry& Registry = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
	Registry.RegisterPoseGenerator(GeneratorClass, &UAnimGenOfflineMovementSourceTestEditor::MakeInstance);
	ON_SCOPE_EXIT
	{
		Registry.UnregisterPoseGenerator(GeneratorClass);
		Registry.RemovePoseGeneratorEditorInstance(Generator);
		Registry.RemovePoseGeneratorEditorInstance(OtherGenerator);
	};
	Section->SetPoseGenerator(Generator, false);
	OtherSection->SetPoseGenerator(OtherGenerator, false);
	Section->SetNeedsRegenerate(false);
	TestTrue(TEXT("Movement source is available on supported sections"), Generator->CanSelectMovementSource());
	TStrongObjectPtr<UAnimGenOfflinePoseGenerator> StandaloneGenerator(NewObject<UAnimGenOfflinePoseGenerator>(GetTransientPackage(), GeneratorClass));
	if (!StandaloneGenerator.Get())
	{
		AddError(TEXT("Standalone generator allocation failed"));
		return false;
	}
	TestFalse(TEXT("Movement source is hidden outside sections"), StandaloneGenerator->CanSelectMovementSource());

	FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	const TSharedRef<IDetailsView> DetailsView = PropertyEditor.CreateDetailView(FDetailsViewArgs());
	DetailsView->RegisterInstancedCustomPropertyLayout(UAnimGenOfflineGeneratorSection::StaticClass(),
		FOnGetDetailCustomizationInstance::CreateLambda([]()
			{
				return FAnimGenOfflineGeneratorSectionDetails::MakeInstance(TWeakPtr<ISequencer>());
			}));
	DetailsView->SetObject(Section.Get());
	TSharedPtr<IPropertyHandle> Property;
	int32 NumMovementRows = 0;
	for (const TSharedRef<IDetailTreeNode>& CategoryNode : DetailsView->GetRootTreeNodes())
	{
		if (CategoryNode->GetNodeName() != FName("Animation Generation"))
		{
			continue;
		}
		TArray<TSharedRef<IDetailTreeNode>> PropertyNodes;
		CategoryNode->GetChildren(PropertyNodes);
		for (int32 PropertyNodeIndex = 0; PropertyNodeIndex < PropertyNodes.Num(); ++PropertyNodeIndex)
		{
			const TSharedRef<IDetailTreeNode> PropertyNode = PropertyNodes[PropertyNodeIndex];
			TArray<TSharedRef<IDetailTreeNode>> ChildNodes;
			PropertyNode->GetChildren(ChildNodes);
			PropertyNodes.Append(ChildNodes);
			const TSharedPtr<IPropertyHandle> Candidate = PropertyNode->CreatePropertyHandle();
			const FProperty* CandidateProperty = Candidate ? Candidate->GetProperty() : nullptr;
			if (CandidateProperty && CandidateProperty->GetFName() == UAnimGenOfflinePoseGenerator::GetMovementSourcePropertyName())
			{
				Property = Candidate;
				++NumMovementRows;
			}
		}
	}
	if (!Property || !Property->IsValidHandle())
	{
		AddError(TEXT("Movement source must expose a standard enum property in the section generation settings"));
		return false;
	}
	TestEqual(TEXT("Movement source appears once across all nested detail rows"), NumMovementRows, 1);
	FMovieSceneAudioTriggerChannel* TransformChannel = Generator->GetTargetTransformChannel();
	if (!TransformChannel)
	{
		AddError(TEXT("Target Transform channel is unavailable"));
		return false;
	}
	TransformChannel->GetData().AddKey(FFrameNumber(40), true);
	const auto TestTargetTransformChannel = [this, Generator](bool bExpectedEnabled)
	{
		FMovieSceneChannelProxyData Channels;
		Generator->RegisterChannels(Channels);
		FMovieSceneChannelProxy ChannelProxy(MoveTemp(Channels));
		for (const FMovieSceneChannelMetaData& Metadata : ChannelProxy.GetMetaData<FMovieSceneAudioTriggerChannel>())
		{
			if (Metadata.Name == FName("TargetTransformChannel"))
			{
				TestEqual(TEXT("Target Transform channel follows the movement source"), Metadata.bEnabled, bExpectedEnabled);
				return;
			}
		}
		AddError(TEXT("Target Transform channel metadata is unavailable"));
	};
	const TSharedRef<FAnimGenOfflineGeneratorSectionEditor> SectionEditor = MakeShared<FAnimGenOfflineGeneratorSectionEditor>(*Section.Get());
	const FText SequencerTitle = SectionEditor->GetSectionTitle();
	const FTextSnapshot SequencerTitleSnapshot(SequencerTitle);
	TestTrue(TEXT("An unchanged title reuses the cached text"), SequencerTitleSnapshot.IdenticalTo(SectionEditor->GetSectionTitle()));
	const FString BaseTitle = GeneratorClass->GetDisplayNameText().ToString();
	TestEqual(TEXT("Movement source follows the section title"), SequencerTitle.ToString(), BaseTitle + TEXT(" - Movement: Sequencer"));
	TestFalse(TEXT("Sequencer mode hides sparse Target Transform markers"), Generator->GetUsesTargetTransforms());
	TestTargetTransformChannel(false);
	TestEqual(TEXT("Section text keeps its original padding"), SectionEditor->GetContentPadding().Left, 8.0f);
	TestEqual(TEXT("The standard enum property can change movement source"),
		Property->SetValue(static_cast<uint8>(EAnimGenOfflineMovementSource::GeneratedAnimation)), FPropertyAccess::Success);
	TestEqual(TEXT("Property edits update the generator"), Generator->GetMovementSource(), EAnimGenOfflineMovementSource::GeneratedAnimation);
	TestTrue(TEXT("Movement edits require regeneration"), Section->GetNeedsRegenerate());
	TestEqual(TEXT("The section title reflects property edits"), SectionEditor->GetSectionTitle().ToString(), BaseTitle + TEXT(" - Movement: Generated Animation"));
	TestTrue(TEXT("Generated Animation mode enables sparse Target Transform markers"), Generator->GetUsesTargetTransforms());
	TestTargetTransformChannel(true);
	TestEqual(TEXT("Other sections retain their own movement source"), OtherGenerator->GetMovementSource(), EAnimGenOfflineMovementSource::Sequencer);
	const FTransaction* PropertyTransaction = TransactionBuffer->GetTransaction(TransactionBuffer->GetQueueLength() - 1);
	if (!PropertyTransaction || !PropertyTransaction->ContainsObject(Generator))
	{
		AddError(TEXT("The enum edit must create this test's undo transaction"));
		return false;
	}
	if (!GEditor->UndoTransaction())
	{
		AddError(TEXT("Movement source undo failed"));
		return false;
	}
	TestEqual(TEXT("Undo restores Sequencer"), Generator->GetMovementSource(), EAnimGenOfflineMovementSource::Sequencer);
	TestFalse(TEXT("Undo restores Target Transform marker visibility"), Generator->GetUsesTargetTransforms());
	TestTargetTransformChannel(false);
	TestTrue(TEXT("Section title follows undo"), SectionEditor->GetSectionTitle().EqualTo(SequencerTitle));
	if (!GEditor->RedoTransaction())
	{
		AddError(TEXT("Movement source redo failed"));
		return false;
	}
	TestEqual(TEXT("Redo restores Generated Animation"), Generator->GetMovementSource(), EAnimGenOfflineMovementSource::GeneratedAnimation);
	TestTrue(TEXT("Redo restores Target Transform marker visibility"), Generator->GetUsesTargetTransforms());
	TestTargetTransformChannel(true);
	TestEqual(TEXT("Movement source changes preserve Target Transform keys"), TransformChannel->GetNumKeys(), 1);
	const FText GeneratedTitle = SectionEditor->GetSectionTitle();
	const FTextSnapshot GeneratedTitleSnapshot(GeneratedTitle);
	TestTrue(TEXT("A changed movement title is cached"), GeneratedTitleSnapshot.IdenticalTo(SectionEditor->GetSectionTitle()));
	FStrProperty* DescriptionProperty = FindFProperty<FStrProperty>(GeneratorClass, FName("AnimDescriptionOverride"));
	if (!DescriptionProperty)
	{
		AddError(TEXT("Animation description property is unavailable"));
		return false;
	}
	DescriptionProperty->SetPropertyValue_InContainer(Generator, TEXT("A person waves."));
	const FText DescriptionTitle = SectionEditor->GetSectionTitle();
	const FString ExpectedDescriptionTitle = BaseTitle + TEXT(" - A person waves. - Movement: Generated Animation");
	TestEqual(TEXT("The section title reflects the generator description"), DescriptionTitle.ToString(), ExpectedDescriptionTitle);
	const FTextSnapshot DescriptionTitleSnapshot(DescriptionTitle);
	TestTrue(TEXT("An unchanged description reuses the cached title"), DescriptionTitleSnapshot.IdenticalTo(SectionEditor->GetSectionTitle()));
	TestFalse(TEXT("A short description stays out of the tooltip"), SectionEditor->GetSectionToolTip().ToString().Contains(TEXT("A person waves.")));

	// A long description keeps its start and end at word boundaries and the movement mode stays in the title, while the tooltip has it in full.
	const FString LongDescription = TEXT("A person walks forward slowly, looks around nervously, then turns and runs in circles.");
	DescriptionProperty->SetPropertyValue_InContainer(Generator, LongDescription);
	TestEqual(TEXT("A long description is shortened in the middle"), SectionEditor->GetSectionTitle().ToString(),
		BaseTitle + TEXT(" - A person walks forward ... turns and runs in circles. - Movement: Generated Animation"));
	TestTrue(TEXT("The tooltip shows the full long description"), SectionEditor->GetSectionToolTip().ToString().StartsWith(LongDescription));
	DescriptionProperty->SetPropertyValue_InContainer(Generator, FString::ChrN(100, TEXT('A')));
	const FString ElidedWord = BaseTitle + TEXT(" - ") + FString::ChrN(28, TEXT('A')) + TEXT(" ... ") + FString::ChrN(27, TEXT('A'))
		+ TEXT(" - Movement: Generated Animation");
	TestEqual(TEXT("A description without spaces is cut to 60 characters"), SectionEditor->GetSectionTitle().ToString(), ElidedWord);
	const FString SixtyCharacters = FString::ChrN(60, TEXT('B'));
	DescriptionProperty->SetPropertyValue_InContainer(Generator, SixtyCharacters);
	TestEqual(TEXT("A description of exactly 60 characters is shown whole"), SectionEditor->GetSectionTitle().ToString(),
		BaseTitle + TEXT(" - ") + SixtyCharacters + TEXT(" - Movement: Generated Animation"));
	TestFalse(TEXT("A description of exactly 60 characters stays out of the tooltip"), SectionEditor->GetSectionToolTip().ToString().Contains(SixtyCharacters));
	DescriptionProperty->SetPropertyValue_InContainer(Generator, FString::ChrN(61, TEXT('C')));
	TestEqual(TEXT("A description of 61 characters is cut to 60"), SectionEditor->GetSectionTitle().ToString(),
		BaseTitle + TEXT(" - ") + FString::ChrN(28, TEXT('C')) + TEXT(" ... ") + FString::ChrN(27, TEXT('C')) + TEXT(" - Movement: Generated Animation"));
	DescriptionProperty->SetPropertyValue_InContainer(Generator, FString::ChrN(30, TEXT(' ')) + LongDescription + FString::ChrN(30, TEXT(' ')));
	TestEqual(TEXT("Whitespace around a long description is ignored"), SectionEditor->GetSectionTitle().ToString(),
		BaseTitle + TEXT(" - A person walks forward ... turns and runs in circles. - Movement: Generated Animation"));

	DescriptionProperty->SetPropertyValue_InContainer(Generator, TEXT(""));
	TestTrue(TEXT("Clearing the description restores the title"), SectionEditor->GetSectionTitle().EqualTo(GeneratedTitle));
	Section->SetPoseGenerator(nullptr, false);
	TestTrue(TEXT("Sections without a generator have no movement suffix"), SectionEditor->GetSectionTitle().EqualTo(FText::FromString(TEXT("No Generator Selected"))));
	return true;
}

#endif
