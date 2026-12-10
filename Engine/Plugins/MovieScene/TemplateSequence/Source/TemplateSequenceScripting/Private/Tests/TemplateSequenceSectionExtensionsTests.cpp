// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TemplateSequenceSectionExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Engine/StaticMeshActor.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "TemplateSequence.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Tracks/TemplateSequenceTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(FTemplateSequencePropertyScalesSpec, "AI.Sequencer.TemplateSequencePropertyScales",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<UTemplateSequence> Template;
	UTemplateSequenceSection* Section = nullptr;
	FMovieSceneBindingProxy Binding;
END_DEFINE_SPEC(FTemplateSequencePropertyScalesSpec)

void FTemplateSequencePropertyScalesSpec::Define()
{
	BeforeEach([this]()
	{
		// FFrame::KismetExecutionMessage also logs the (empty) script call stack when called from native code.
		AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, -1);

		Template.Reset(NewObject<UTemplateSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Template->Initialize();
		UMovieScene* const TemplateMovieScene = Template->GetMovieScene();
		Binding = FMovieSceneBindingProxy(TemplateMovieScene->AddPossessable(TEXT("Mesh"), AStaticMeshActor::StaticClass()), Template.Get());
		TemplateMovieScene->AddTrack<UMovieSceneFloatTrack>(Binding.BindingID)->SetPropertyNameAndPath(TEXT("Intensity"), TEXT("Intensity"));
		TemplateMovieScene->AddTrack<UMovieScene3DTransformTrack>(Binding.BindingID)->SetPropertyNameAndPath(TEXT("Transform"), TEXT("Transform"));
		TemplateMovieScene->AddTrack<UMovieSceneBoolTrack>(Binding.BindingID)->SetPropertyNameAndPath(TEXT("bHidden"), TEXT("bHidden"));

		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
		UTemplateSequenceTrack* const Track = Sequence->GetMovieScene()->AddTrack<UTemplateSequenceTrack>();
		Section = CastChecked<UTemplateSequenceSection>(Track->CreateNewSection());
		Track->AddSection(*Section);
		Section->SetSequence(Template.Get());
	});

	AfterEach([this]()
	{
		Section = nullptr;
		Binding = FMovieSceneBindingProxy();
		Sequence.Reset();
		Template.Reset();
	});

	It("adds a multiplier with a default of 1 at the returned channel index", [this]()
	{
		TestEqual(TEXT("Float index"), UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, TEXT("Intensity"), ETemplateSectionPropertyScaleType::FloatProperty), 0);
		TestEqual(TEXT("Location index"), UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, TEXT("Transform"), ETemplateSectionPropertyScaleType::TransformPropertyLocationOnly), 1);
		TestEqual(TEXT("Two multipliers"), Section->PropertyScales.Num(), 2);
		if (Section->PropertyScales.Num() != 2)
		{
			return;
		}

		const FTemplateSectionPropertyScale& Location = Section->PropertyScales[1];
		TestEqual(TEXT("Object binding"), Location.ObjectBinding, Binding.BindingID);
		TestEqual(TEXT("Property name"), Location.PropertyBinding.PropertyName, FName("Transform"));
		TestEqual(TEXT("Property path"), Location.PropertyBinding.PropertyPath, FName("Transform"));
		TestTrue(TEXT("Scale type"), Location.PropertyScaleType == ETemplateSectionPropertyScaleType::TransformPropertyLocationOnly);
		TestEqual(TEXT("Default multiplier"), Location.FloatChannel.GetDefault().Get(0.f), 1.f);

		const TArrayView<FMovieSceneFloatChannel*> Channels = Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
		TestEqual(TEXT("Two channels"), Channels.Num(), 2);
		TestTrue(TEXT("Channel index matches the multiplier index"), Channels.Num() == 2 && Channels[1] == &Location.FloatChannel);
	});

	It("returns the multipliers by value", [this]()
	{
		UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, TEXT("Intensity"), ETemplateSectionPropertyScaleType::FloatProperty);

		TArray<FTemplateSectionPropertyScale> Copy = UTemplateSequenceSectionExtensions::GetPropertyScales(Section);
		TestEqual(TEXT("One entry"), Copy.Num(), 1);
		if (Copy.Num() == 1)
		{
			TestEqual(TEXT("Entry path"), Copy[0].PropertyBinding.PropertyPath, FName("Intensity"));
		}

		Copy.Empty();
		TestEqual(TEXT("Emptying the copy leaves the section alone"), Section->PropertyScales.Num(), 1);
		TestEqual(TEXT("Channel proxy still has the multiplier"), Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>().Num(), 1);
	});

	It("refuses bindings and properties the template sequence does not animate", [this]()
	{
		AddExpectedErrorPlain(TEXT("Cannot find the binding in the template sequence"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedErrorPlain(TEXT("The binding must belong to the section's template sequence"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedErrorPlain(TEXT("The template sequence does not animate Missing on this binding"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedErrorPlain(TEXT("Cannot add a property multiplier with an empty property path"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedErrorPlain(TEXT("does not support this property multiplier type"), EAutomationExpectedErrorFlags::Contains, 3);
		AddExpectedErrorPlain(TEXT("The template sequence animates Intensity on this binding more than once"), EAutomationExpectedErrorFlags::Contains, 1);

		TestEqual(TEXT("Unknown binding"), UTemplateSequenceSectionExtensions::AddPropertyScale(Section, FMovieSceneBindingProxy(FGuid::NewGuid(), Template.Get()), TEXT("Intensity"), ETemplateSectionPropertyScaleType::FloatProperty), INDEX_NONE);
		TestEqual(TEXT("Binding from another sequence"), UTemplateSequenceSectionExtensions::AddPropertyScale(Section, FMovieSceneBindingProxy(Binding.BindingID, Sequence.Get()), TEXT("Intensity"), ETemplateSectionPropertyScaleType::FloatProperty), INDEX_NONE);
		TestEqual(TEXT("Missing property"), UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, TEXT("Missing"), ETemplateSectionPropertyScaleType::FloatProperty), INDEX_NONE);
		Template->GetMovieScene()->AddTrack<UMovieSceneFloatTrack>(Binding.BindingID);
		TestEqual(TEXT("Empty path does not match the unnamed track"), UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, FString(), ETemplateSectionPropertyScaleType::FloatProperty), INDEX_NONE);
		TestEqual(TEXT("Location type on a float track"), UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, TEXT("Intensity"), ETemplateSectionPropertyScaleType::TransformPropertyLocationOnly), INDEX_NONE);
		TestEqual(TEXT("Float type on a transform track"), UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, TEXT("Transform"), ETemplateSectionPropertyScaleType::FloatProperty), INDEX_NONE);
		TestEqual(TEXT("Bool track"), UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, TEXT("bHidden"), ETemplateSectionPropertyScaleType::FloatProperty), INDEX_NONE);
		Template->GetMovieScene()->AddTrack<UMovieSceneFloatTrack>(Binding.BindingID)->SetPropertyNameAndPath(TEXT("Intensity"), TEXT("Intensity"));
		TestEqual(TEXT("Ambiguous property"), UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, TEXT("Intensity"), ETemplateSectionPropertyScaleType::FloatProperty), INDEX_NONE);
		TestEqual(TEXT("Nothing added"), Section->PropertyScales.Num(), 0);
	});

	It("refuses a duplicate, a section without a template sequence and a null section", [this]()
	{
		AddExpectedErrorPlain(TEXT("A property multiplier already exists for Intensity"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedErrorPlain(TEXT("Cannot add a property multiplier to a section without a template sequence"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedErrorPlain(TEXT("Cannot add a property multiplier to a null section"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedErrorPlain(TEXT("Cannot remove a property multiplier from a null section"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedErrorPlain(TEXT("Cannot read the property multipliers of a null section"), EAutomationExpectedErrorFlags::Contains, 1);

		TestEqual(TEXT("First add"), UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, TEXT("Intensity"), ETemplateSectionPropertyScaleType::FloatProperty), 0);
		TestEqual(TEXT("Duplicate"), UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, TEXT("Intensity"), ETemplateSectionPropertyScaleType::FloatProperty), INDEX_NONE);
		Section->SetSequence(nullptr);
		TestEqual(TEXT("No template sequence"), UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, TEXT("Transform"), ETemplateSectionPropertyScaleType::TransformPropertyLocationOnly), INDEX_NONE);
		TestEqual(TEXT("Only the first add remains"), Section->PropertyScales.Num(), 1);

		TestEqual(TEXT("Null section add"), UTemplateSequenceSectionExtensions::AddPropertyScale(nullptr, Binding, TEXT("Intensity"), ETemplateSectionPropertyScaleType::FloatProperty), INDEX_NONE);
		UTemplateSequenceSectionExtensions::RemovePropertyScale(nullptr, 0);
		TestEqual(TEXT("Null section read"), UTemplateSequenceSectionExtensions::GetPropertyScales(nullptr).Num(), 0);
	});

	It("removes by index and refuses an out of range index", [this]()
	{
		AddExpectedErrorPlain(TEXT("Property multiplier index 2 is out of range"), EAutomationExpectedErrorFlags::Contains, 1);

		UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, TEXT("Intensity"), ETemplateSectionPropertyScaleType::FloatProperty);
		UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, TEXT("Transform"), ETemplateSectionPropertyScaleType::TransformPropertyRotationOnly);

		UTemplateSequenceSectionExtensions::RemovePropertyScale(Section, 2);
		TestEqual(TEXT("Out of range leaves both"), Section->PropertyScales.Num(), 2);

		UTemplateSequenceSectionExtensions::RemovePropertyScale(Section, 0);
		TestEqual(TEXT("One multiplier left"), Section->PropertyScales.Num(), 1);
		if (Section->PropertyScales.Num() == 1)
		{
			TestEqual(TEXT("The rotation multiplier remains"), Section->PropertyScales[0].PropertyBinding.PropertyPath, FName("Transform"));
		}
		TestEqual(TEXT("One channel left"), Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>().Num(), 1);
	});

	It("refuses to write a locked section but still reads it", [this]()
	{
		AddExpectedErrorPlain(TEXT("The owning section is locked and read-only"), EAutomationExpectedErrorFlags::Contains, 2);

		UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, TEXT("Intensity"), ETemplateSectionPropertyScaleType::FloatProperty);
		Section->SetIsLocked(true);
		TestEqual(TEXT("Locked add"), UTemplateSequenceSectionExtensions::AddPropertyScale(Section, Binding, TEXT("Transform"), ETemplateSectionPropertyScaleType::TransformPropertyLocationOnly), INDEX_NONE);
		UTemplateSequenceSectionExtensions::RemovePropertyScale(Section, 0);
		TestEqual(TEXT("Locked section unchanged"), Section->PropertyScales.Num(), 1);
		TestEqual(TEXT("Locked section readable"), UTemplateSequenceSectionExtensions::GetPropertyScales(Section).Num(), 1);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
