// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneSectionExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/BlueprintExceptionInfo.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Containers/Set.h"
#include "Delegates/IDelegateInstance.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "ExtensionLibraries/MovieSceneSequenceExtensions.h"
#include "IAssetTools.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "MovieScene.h"
#include "MovieSceneScriptingChannel.h"
#include "MovieSceneTrackExtensionsTests.h"
#include "ScopedTransaction.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneDoubleSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/Class.h"
#include "UObject/GarbageCollection.h"
#include "UObject/ObjectPtr.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::SequencerScripting::Tests
{
	// The first numeric channel of a section, failing the running test instead of indexing an empty result.
	inline bool FindFirstNumericChannel(FAutomationTestBase& Test, UMovieSceneSection* Section, FMovieSceneNumericChannelDescriptor& OutChannel)
	{
		const TArray<FMovieSceneNumericChannelDescriptor> Channels = UMovieSceneSectionExtensions::GetNumericChannels(Section);
		if (!Test.TestTrue(TEXT("The section exposes a numeric channel"), !Channels.IsEmpty()))
		{
			return false;
		}
		OutChannel = Channels[0];
		return true;
	}

	struct FNumericChannelAssetFixture
	{
		FNumericChannelAssetFixture()
			: Owner(*FGuid::NewGuid().ToString())
			, FolderPath(FString::Printf(TEXT("/Game/Automation/NumericChannelPermissions/%s"), *Owner.ToString()))
		{
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), "Sequence", RF_Public | RF_Standalone | RF_Transactional));
			Sequence->Initialize();
			Section.Reset(NewObject<UMovieSceneFloatSection>(Sequence->GetMovieScene(), NAME_None, RF_Transactional));
			Package->SetDirtyFlag(false);
		}

		~FNumericChannelAssetFixture()
		{
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
			IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(Owner);
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		}

		FName Owner;
		FString FolderPath;
		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<UMovieSceneFloatSection> Section;
	};
}

BEGIN_DEFINE_SPEC(FMovieSceneSectionNumericChannelsSpec, "AI.Sequencer.MovieSceneSectionNumericChannels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<UMovieSceneFloatSection> FloatSection;
	TStrongObjectPtr<UMovieSceneFloatSection> OtherFloatSection;
	TStrongObjectPtr<UMovieSceneDoubleSection> DoubleSection;
END_DEFINE_SPEC(FMovieSceneSectionNumericChannelsSpec)

void FMovieSceneSectionNumericChannelsSpec::Define()
{
	BeforeEach([this]()
	{
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
		UMovieScene* Scene = Sequence->GetMovieScene();
		FloatSection.Reset(NewObject<UMovieSceneFloatSection>(Scene, NAME_None, RF_Transactional));
		OtherFloatSection.Reset(NewObject<UMovieSceneFloatSection>(Scene, NAME_None, RF_Transactional));
		DoubleSection.Reset(NewObject<UMovieSceneDoubleSection>(Scene, NAME_None, RF_Transactional));
	});

	AfterEach([this]()
	{
		DoubleSection.Reset();
		OtherFloatSection.Reset();
		FloatSection.Reset();
		Sequence.Reset();
	});

	It("exposes numeric channel operations on the section library without new Blueprint calls", [this]()
	{
		UClass* Provider = UMovieSceneSectionExtensions::StaticClass();
		TestTrue(TEXT("Provider interface"), Provider->ImplementsInterface(UToolsetProvider::StaticClass()));
		const TSet<FName> ReadNames = { "GetNumericChannels", "GetKeys", "GetKeyTime", "GetFloatKeyValue", "GetDoubleKeyValue", "HasDefault", "GetFloatDefault", "GetDoubleDefault", "GetShowCurve" };
		const TSet<FName> WriteNames = { "AddFloatKey", "AddDoubleKey", "RemoveKey", "SetKeyTime", "SetFloatKeyValue", "SetDoubleKeyValue", "SetFloatDefault", "SetDoubleDefault", "RemoveDefault", "SetShowCurve" };
		int32 Count = 0;
		TSet<FName> ExpectedNames = ReadNames;
		ExpectedNames.Append(WriteNames);
		for (const FName Name : ExpectedNames)
		{
			const UFunction* Function = Provider->FindFunctionByName(Name);
			if (!TestNotNull(TEXT("Method exists on its native owner"), Function))
			{
				continue;
			}
			++Count;
			TestTrue(TEXT("MCP callable"), Function->HasMetaData("AICallable"));
			TestTrue(TEXT("Selected method"), ReadNames.Contains(Name) || WriteNames.Contains(Name));
			TestTrue(TEXT("Static"), Function->HasAnyFunctionFlags(FUNC_Static));
			TestTrue(TEXT("Python callable"), Function->HasMetaData("PythonCallable"));
			TestFalse(TEXT("No added Blueprint method"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
			TestEqual(TEXT("Access mode"), Function->GetMetaData("AIAccessMode"),
				ReadNames.Contains(Name) ? FString(TEXT("Read")) : FString(TEXT("Write")));
		}
		TestEqual(TEXT("Tool count"), Count, 19);
	});

	It("finds float and double descriptors and preserves display/subframe units across GC", [this]()
	{
		UMovieSceneSequenceExtensions::SetDisplayRate(Sequence.Get(), FFrameRate(24, 1));
		UMovieSceneSequenceExtensions::SetTickResolution(Sequence.Get(), FFrameRate(48000, 1));
		const TArray<FMovieSceneNumericChannelDescriptor> FloatChannels = UMovieSceneSectionExtensions::GetNumericChannels(FloatSection.Get());
		const TArray<FMovieSceneNumericChannelDescriptor> DoubleChannels = UMovieSceneSectionExtensions::GetNumericChannels(DoubleSection.Get());
		if (!TestEqual(TEXT("One float channel"), FloatChannels.Num(), 1)
			|| !TestEqual(TEXT("One double channel"), DoubleChannels.Num(), 1))
		{
			return;
		}
		TestTrue(TEXT("Float type"), FloatChannels[0].ChannelType == EMovieSceneNumericChannelType::Float);
		TestTrue(TEXT("Double type"), DoubleChannels[0].ChannelType == EMovieSceneNumericChannelType::Double);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		const FMovieSceneNumericKeyDescriptor FloatKey = UMovieSceneSectionExtensions::AddFloatKey(FloatChannels[0], 10, 1.25f, 0.5f);
		const FMovieSceneNumericKeyDescriptor DoubleKey = UMovieSceneSectionExtensions::AddDoubleKey(DoubleChannels[0], 20, 123456.125);
		TestTrue(TEXT("Float key identity"), FloatKey.KeyHandleId != 0);
		TestTrue(TEXT("Double key identity"), DoubleKey.KeyHandleId != 0);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		TestEqual(TEXT("Float key query"), UMovieSceneSectionExtensions::GetKeys(FloatChannels[0]).Num(), 1);
		TestEqual(TEXT("Double key query"), UMovieSceneSectionExtensions::GetKeys(DoubleChannels[0]).Num(), 1);
		TestEqual(TEXT("Float key display frame"), UMovieSceneSectionExtensions::GetKeyTime(FloatChannels[0], FloatKey).GetFrame().Value, 10);
		TestEqual(TEXT("Float key display subframe"), UMovieSceneSectionExtensions::GetKeyTime(FloatChannels[0], FloatKey).GetSubFrame(), 0.5f);
		TestEqual(TEXT("Double key display frame"), UMovieSceneSectionExtensions::GetKeyTime(DoubleChannels[0], DoubleKey).GetFrame().Value, 20);
		TestEqual(TEXT("Float key value"), UMovieSceneSectionExtensions::GetFloatKeyValue(FloatChannels[0], FloatKey), 1.25f);
		TestEqual(TEXT("Double key value"), UMovieSceneSectionExtensions::GetDoubleKeyValue(DoubleChannels[0], DoubleKey), 123456.125);
		const TArray<UMovieSceneScriptingChannel*> FloatProxies = UMovieSceneSectionExtensions::GetAllChannels(FloatSection.Get());
		const TArray<UMovieSceneScriptingChannel*> DoubleProxies = UMovieSceneSectionExtensions::GetAllChannels(DoubleSection.Get());
		if (!TestTrue(TEXT("Both sections expose a scripting channel"), !FloatProxies.IsEmpty() && !DoubleProxies.IsEmpty()))
		{
			return;
		}
		const TArray<UMovieSceneScriptingKey*> FloatScriptKeys = FloatProxies[0]->GetKeys();
		const TArray<UMovieSceneScriptingKey*> DoubleScriptKeys = DoubleProxies[0]->GetKeys();
		if (!TestTrue(TEXT("Both scripting channels expose their key"), !FloatScriptKeys.IsEmpty() && !DoubleScriptKeys.IsEmpty()))
		{
			return;
		}
		TestEqual(TEXT("Float tick with subframe"), FloatScriptKeys[0]->GetTime(EMovieSceneTimeUnit::TickResolution).GetFrame().Value, 21000);
		TestEqual(TEXT("Double tick"), DoubleScriptKeys[0]->GetTime(EMovieSceneTimeUnit::TickResolution).GetFrame().Value, 40000);
	});

	It("reads and edits key time and typed values across GC with change notifications", [this]()
	{
		UMovieSceneSequenceExtensions::SetDisplayRate(Sequence.Get(), FFrameRate(24, 1));
		UMovieSceneSequenceExtensions::SetTickResolution(Sequence.Get(), FFrameRate(48000, 1));
		FMovieSceneNumericChannelDescriptor FloatChannel;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, FloatSection.Get(), FloatChannel))
		{
			return;
		}
		FMovieSceneNumericChannelDescriptor DoubleChannel;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, DoubleSection.Get(), DoubleChannel))
		{
			return;
		}
		const FMovieSceneNumericKeyDescriptor FloatKey = UMovieSceneSectionExtensions::AddFloatKey(FloatChannel, 10, 1.25f, 0.5f);
		const FMovieSceneNumericKeyDescriptor DoubleKey = UMovieSceneSectionExtensions::AddDoubleKey(DoubleChannel, 20, 123456789.123456);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		TestEqual(TEXT("Float display frame"), UMovieSceneSectionExtensions::GetKeyTime(FloatChannel, FloatKey).GetFrame().Value, 10);
		TestEqual(TEXT("Float display subframe"), UMovieSceneSectionExtensions::GetKeyTime(FloatChannel, FloatKey).GetSubFrame(), 0.5f);
		TestEqual(TEXT("Double tick frame"), UMovieSceneSectionExtensions::GetKeyTime(DoubleChannel, DoubleKey, EMovieSceneTimeUnit::TickResolution).GetFrame().Value, 40000);
		TestEqual(TEXT("Initial float value"), UMovieSceneSectionExtensions::GetFloatKeyValue(FloatChannel, FloatKey), 1.25f);
		TestTrue(TEXT("Initial double precision"), FMath::Abs(UMovieSceneSectionExtensions::GetDoubleKeyValue(DoubleChannel, DoubleKey) - 123456789.123456) < 0.000001);
		int32 ChangeCount = 0;
		const FDelegateHandle ChangeHandle = Sequence->GetMovieScene()->OnChannelChangedWithTime().AddLambda(
			[&ChangeCount](const TArray<FFrameNumber>&, const FMovieSceneChannelMetaData*, UMovieSceneSection*)
			{
				++ChangeCount;
			});
		UMovieSceneSectionExtensions::SetKeyTime(FloatChannel, FloatKey, 12, 0.25f);
		UMovieSceneSectionExtensions::SetKeyTime(DoubleChannel, DoubleKey, 45000, 0.f, EMovieSceneTimeUnit::TickResolution);
		UMovieSceneSectionExtensions::SetFloatKeyValue(FloatChannel, FloatKey, 2.75f);
		UMovieSceneSectionExtensions::SetDoubleKeyValue(DoubleChannel, DoubleKey, 987654321.654321);
		Sequence->GetMovieScene()->OnChannelChangedWithTime().Remove(ChangeHandle);
		TestEqual(TEXT("Float moved tick frame"), UMovieSceneSectionExtensions::GetKeyTime(FloatChannel, FloatKey, EMovieSceneTimeUnit::TickResolution).GetFrame().Value, 24500);
		TestEqual(TEXT("Double moved tick frame"), UMovieSceneSectionExtensions::GetKeyTime(DoubleChannel, DoubleKey, EMovieSceneTimeUnit::TickResolution).GetFrame().Value, 45000);
		TestEqual(TEXT("Updated float value"), UMovieSceneSectionExtensions::GetFloatKeyValue(FloatChannel, FloatKey), 2.75f);
		TestTrue(TEXT("Updated double precision"), FMath::Abs(UMovieSceneSectionExtensions::GetDoubleKeyValue(DoubleChannel, DoubleKey) - 987654321.654321) < 0.000001);
		TestEqual(TEXT("Key edit notifications"), ChangeCount, 4);
	});

	It("edits and removes one key of a dense channel through its descriptor", [this]()
	{
		FMovieSceneNumericChannelDescriptor Channel;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, FloatSection.Get(), Channel))
		{
			return;
		}
		constexpr int32 KeyCount = 64;
		constexpr int32 EditedIndex = 40;
		TArray<FMovieSceneNumericKeyDescriptor> Keys;
		for (int32 Frame = 0; Frame < KeyCount; ++Frame)
		{
			Keys.Add(UMovieSceneSectionExtensions::AddFloatKey(Channel, Frame, static_cast<float>(Frame)));
		}
		UMovieSceneSectionExtensions::SetFloatKeyValue(Channel, Keys[EditedIndex], 999.f);
		UMovieSceneSectionExtensions::SetKeyTime(Channel, Keys[EditedIndex], 100);
		TestEqual(TEXT("Edited key value"), UMovieSceneSectionExtensions::GetFloatKeyValue(Channel, Keys[EditedIndex]), 999.f);
		TestEqual(TEXT("Edited key frame"), UMovieSceneSectionExtensions::GetKeyTime(Channel, Keys[EditedIndex]).GetFrame().Value, 100);
		for (int32 Index = 0; Index < KeyCount; ++Index)
		{
			if (Index != EditedIndex)
			{
				TestEqual(*FString::Printf(TEXT("Key %d keeps its value"), Index), UMovieSceneSectionExtensions::GetFloatKeyValue(Channel, Keys[Index]), static_cast<float>(Index));
				TestEqual(*FString::Printf(TEXT("Key %d keeps its frame"), Index), UMovieSceneSectionExtensions::GetKeyTime(Channel, Keys[Index]).GetFrame().Value, Index);
			}
		}
		UMovieSceneSectionExtensions::RemoveKey(Channel, Keys[EditedIndex]);
		TestEqual(TEXT("Only the edited key is removed"), UMovieSceneSectionExtensions::GetKeys(Channel).Num(), KeyCount - 1);
		TestEqual(TEXT("A neighbour survives the removal"), UMovieSceneSectionExtensions::GetFloatKeyValue(Channel, Keys[EditedIndex + 1]), static_cast<float>(EditedIndex + 1));
	});

	It("rejects numeric keys whose display frame overflows the tick resolution", [this]()
	{
		UMovieSceneSequenceExtensions::SetDisplayRate(Sequence.Get(), FFrameRate(24, 1));
		UMovieSceneSequenceExtensions::SetTickResolution(Sequence.Get(), FFrameRate(24000, 1));
		FMovieSceneNumericChannelDescriptor Channel;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, FloatSection.Get(), Channel))
		{
			return;
		}
		const FMovieSceneNumericKeyDescriptor Key = UMovieSceneSectionExtensions::AddFloatKey(Channel, 10, 1.f);
		FMovieSceneNumericKeyDescriptor Rejected;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Channel, &Key, &Rejected]()
		{
			Rejected = UMovieSceneSectionExtensions::AddFloatKey(Channel, 3000000, 2.f);
			UMovieSceneSectionExtensions::SetKeyTime(Channel, Key, 3000000);
		});
		TestEqual(TEXT("No key was added"), Rejected.KeyHandleId, 0u);
		TestEqual(TEXT("One error per rejected call"), Errors.Num(), 2);
		TestTrue(TEXT("Overflow diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("The frame range is too large for the sequence tick resolution")));
		TestEqual(TEXT("The channel still holds one key"), UMovieSceneSectionExtensions::GetKeys(Channel).Num(), 1);
		TestEqual(TEXT("The existing key did not move"), UMovieSceneSectionExtensions::GetKeyTime(Channel, Key).GetFrame().Value, 10);
	});

	It("adds float keys with smart-auto interpolation by default", [this]()
	{
		FMovieSceneNumericChannelDescriptor FloatChannel;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, FloatSection.Get(), FloatChannel))
		{
			return;
		}
		const FMovieSceneNumericKeyDescriptor Key = UMovieSceneSectionExtensions::AddFloatKey(FloatChannel, 1, 1.f);
		TestTrue(TEXT("Key added"), Key.KeyHandleId != 0);
		TestEqual(TEXT("Key display frame"), UMovieSceneSectionExtensions::GetKeyTime(FloatChannel, Key).GetFrame().Value, 1);
		TestEqual(TEXT("Key value"), UMovieSceneSectionExtensions::GetFloatKeyValue(FloatChannel, Key), 1.f);
		const TArrayView<const FMovieSceneFloatValue> Values = FloatSection->GetChannel().GetValues();
		if (TestEqual(TEXT("One key"), Values.Num(), 1))
		{
			TestTrue(TEXT("Cubic interpolation"), Values[0].InterpMode == ERichCurveInterpMode::RCIM_Cubic);
			TestTrue(TEXT("Smart-auto tangents"), Values[0].TangentMode == ERichCurveTangentMode::RCTM_SmartAuto);
		}
	});

	It("raises and returns no descriptors when channel names are ambiguous", [this]()
	{
		TStrongObjectPtr<UMovieSceneDuplicateChannelNameSection> Ambiguous(
			NewObject<UMovieSceneDuplicateChannelNameSection>(Sequence->GetMovieScene(), NAME_None, RF_Transactional));
		TArray<FMovieSceneNumericChannelDescriptor> Channels;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Channels, &Ambiguous]()
		{
			Channels = UMovieSceneSectionExtensions::GetNumericChannels(Ambiguous.Get());
		});
		TestTrue(TEXT("Single ambiguity error"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("A float channel name is ambiguous in its section")));
		TestTrue(TEXT("No partial descriptors"), Channels.IsEmpty());
	});

	It("sets, reads, and clears type-specific defaults without rounding double values to float", [this]()
	{
		FMovieSceneNumericChannelDescriptor FloatChannel;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, FloatSection.Get(), FloatChannel))
		{
			return;
		}
		FMovieSceneNumericChannelDescriptor DoubleChannel;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, DoubleSection.Get(), DoubleChannel))
		{
			return;
		}
		TestFalse(TEXT("No float default initially"), UMovieSceneSectionExtensions::HasDefault(FloatChannel));
		TestFalse(TEXT("No double default initially"), UMovieSceneSectionExtensions::HasDefault(DoubleChannel));
		UMovieSceneSectionExtensions::SetFloatDefault(FloatChannel, 1.25f);
		UMovieSceneSectionExtensions::SetDoubleDefault(DoubleChannel, 123456789.123456);
		TestTrue(TEXT("Float default present"), UMovieSceneSectionExtensions::HasDefault(FloatChannel));
		TestTrue(TEXT("Double default present"), UMovieSceneSectionExtensions::HasDefault(DoubleChannel));
		TestEqual(TEXT("Float default"), UMovieSceneSectionExtensions::GetFloatDefault(FloatChannel), 1.25f);
		TestTrue(TEXT("Double precision retained"), FMath::Abs(UMovieSceneSectionExtensions::GetDoubleDefault(DoubleChannel) - 123456789.123456) < 0.000001);
		UMovieSceneSectionExtensions::RemoveDefault(FloatChannel);
		UMovieSceneSectionExtensions::RemoveDefault(DoubleChannel);
		TestFalse(TEXT("Float default cleared"), UMovieSceneSectionExtensions::HasDefault(FloatChannel));
		TestFalse(TEXT("Double default cleared"), UMovieSceneSectionExtensions::HasDefault(DoubleChannel));
	});

	It("rejects foreign and stale key descriptors without deleting either channel's keys", [this]()
	{
		FMovieSceneNumericChannelDescriptor First;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, FloatSection.Get(), First))
		{
			return;
		}
		FMovieSceneNumericChannelDescriptor Second;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, OtherFloatSection.Get(), Second))
		{
			return;
		}
		const FMovieSceneNumericKeyDescriptor FirstKey = UMovieSceneSectionExtensions::AddFloatKey(First, 1, 1.f);
		const FMovieSceneNumericKeyDescriptor SecondKey = UMovieSceneSectionExtensions::AddFloatKey(Second, 2, 2.f);
		using namespace UE::SequencerScripting::Tests;
		TestTrue(TEXT("Foreign key error"), IsSingleError(CaptureScriptErrors([&]()
		{
			UMovieSceneSectionExtensions::RemoveKey(First, SecondKey);
		}), TEXT("The key descriptor belongs to another numeric channel")));
		TestEqual(TEXT("First key retained"), UMovieSceneSectionExtensions::GetKeys(First).Num(), 1);
		TestEqual(TEXT("Second key retained"), UMovieSceneSectionExtensions::GetKeys(Second).Num(), 1);
		UMovieSceneSectionExtensions::RemoveKey(First, FirstKey);
		TestTrue(TEXT("Owned key removed"), UMovieSceneSectionExtensions::GetKeys(First).IsEmpty());
		TestTrue(TEXT("Stale key error"), IsSingleError(CaptureScriptErrors([&]()
		{
			UMovieSceneSectionExtensions::RemoveKey(First, FirstKey);
		}), TEXT("The key is no longer present in this numeric channel")));
		TestEqual(TEXT("Other channel still retained"), UMovieSceneSectionExtensions::GetKeys(Second).Num(), 1);
		const FMovieSceneNumericKeyDescriptor Replacement = UMovieSceneSectionExtensions::AddFloatKey(First, 1, 3.f);
		TestTrue(TEXT("Replacement has a new identity"), Replacement.KeyHandleId != FirstKey.KeyHandleId);
		TestTrue(TEXT("Replacement rejection error"), IsSingleError(CaptureScriptErrors([&]()
		{
			UMovieSceneSectionExtensions::RemoveKey(First, FirstKey);
		}), TEXT("The key is no longer present in this numeric channel")));
		TestEqual(TEXT("Old identity cannot remove replacement"), UMovieSceneSectionExtensions::GetKeys(First).Num(), 1);
	});

	It("keeps key ownership distinct across channels in one section", [this]()
	{
		TStrongObjectPtr<UMovieScene3DTransformSection> TransformSection(NewObject<UMovieScene3DTransformSection>(Sequence->GetMovieScene(), NAME_None, RF_Transactional));
		const TArray<FMovieSceneNumericChannelDescriptor> Channels = UMovieSceneSectionExtensions::GetNumericChannels(TransformSection.Get());
		if (!TestTrue(TEXT("Multiple transform channels"), Channels.Num() >= 2))
		{
			return;
		}
		TArray<FMovieSceneNumericChannelDescriptor> DoubleChannels;
		for (const FMovieSceneNumericChannelDescriptor& Channel : Channels)
		{
			if (Channel.ChannelType == EMovieSceneNumericChannelType::Double)
			{
				DoubleChannels.Add(Channel);
			}
		}
		if (!TestTrue(TEXT("Multiple double channels"), DoubleChannels.Num() >= 2))
		{
			return;
		}
		TestTrue(TEXT("Same section"), DoubleChannels[0].Section.Get() == DoubleChannels[1].Section.Get());
		const FMovieSceneNumericKeyDescriptor FirstKey = UMovieSceneSectionExtensions::AddDoubleKey(DoubleChannels[0], 1, 1.0);
		const FMovieSceneNumericKeyDescriptor SecondKey = UMovieSceneSectionExtensions::AddDoubleKey(DoubleChannels[1], 2, 2.0);
		TestTrue(TEXT("Same-section foreign key error"), UE::SequencerScripting::Tests::IsSingleError(
			UE::SequencerScripting::Tests::CaptureScriptErrors([&]()
			{
				UMovieSceneSectionExtensions::RemoveKey(DoubleChannels[0], SecondKey);
			}), TEXT("The key descriptor belongs to another numeric channel")));
		TestEqual(TEXT("First channel retained"), UMovieSceneSectionExtensions::GetKeys(DoubleChannels[0]).Num(), 1);
		TestEqual(TEXT("Second channel retained"), UMovieSceneSectionExtensions::GetKeys(DoubleChannels[1]).Num(), 1);
		UMovieSceneSectionExtensions::RemoveKey(DoubleChannels[0], FirstKey);
		TestTrue(TEXT("Owned channel removed"), UMovieSceneSectionExtensions::GetKeys(DoubleChannels[0]).IsEmpty());
	});

	It("rejects foreign, wrong-type, stale, and locked key operations", [this]()
	{
		FMovieSceneNumericChannelDescriptor First;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, FloatSection.Get(), First))
		{
			return;
		}
		FMovieSceneNumericChannelDescriptor Second;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, OtherFloatSection.Get(), Second))
		{
			return;
		}
		const FMovieSceneNumericKeyDescriptor FirstKey = UMovieSceneSectionExtensions::AddFloatKey(First, 1, 1.f);
		const FMovieSceneNumericKeyDescriptor SecondKey = UMovieSceneSectionExtensions::AddFloatKey(Second, 2, 2.f);
		using namespace UE::SequencerScripting::Tests;
		TestTrue(TEXT("Foreign key rejected"), IsSingleError(CaptureScriptErrors([&]()
		{
			UMovieSceneSectionExtensions::SetFloatKeyValue(First, SecondKey, 9.f);
		}), TEXT("The key descriptor belongs to another numeric channel")));
		double WrongTypeValue = -1.0;
		TestTrue(TEXT("Wrong type error"), IsSingleError(CaptureScriptErrors([&]()
		{
			WrongTypeValue = UMovieSceneSectionExtensions::GetDoubleKeyValue(First, FirstKey);
		}), TEXT("A double numeric channel is required")));
		TestEqual(TEXT("Wrong type rejected"), WrongTypeValue, 0.0);
		FloatSection->SetIsLocked(true);
		const TArray<FString> LockedErrors = CaptureScriptErrors([&]()
		{
			UMovieSceneSectionExtensions::SetKeyTime(First, FirstKey, 5);
			UMovieSceneSectionExtensions::SetFloatKeyValue(First, FirstKey, 9.f);
		});
		TestEqual(TEXT("Locked key write errors"), LockedErrors.Num(), 2);
		TestTrue(TEXT("Locked section diagnostic"), AllErrorsContain(LockedErrors, TEXT("The owning section is locked and read-only")));
		TestEqual(TEXT("Locked key value unchanged"), UMovieSceneSectionExtensions::GetFloatKeyValue(First, FirstKey), 1.f);
		FloatSection->SetIsLocked(false);
		UMovieSceneSectionExtensions::RemoveKey(First, FirstKey);
		int32 StaleFrame = -1;
		const TArray<FString> StaleErrors = CaptureScriptErrors([&]()
		{
			StaleFrame = UMovieSceneSectionExtensions::GetKeyTime(First, FirstKey).GetFrame().Value;
			UMovieSceneSectionExtensions::SetFloatKeyValue(First, FirstKey, 9.f);
		});
		TestEqual(TEXT("Stale key time"), StaleFrame, 0);
		TestEqual(TEXT("Stale key errors"), StaleErrors.Num(), 2);
		TestTrue(TEXT("Stale key diagnostic"), AllErrorsContain(StaleErrors, TEXT("The key is no longer present in this numeric channel")));
		TestEqual(TEXT("Foreign channel unchanged"), UMovieSceneSectionExtensions::GetFloatKeyValue(Second, SecondKey), 2.f);
	});

	It("checks invalid descriptors, numeric type, and locked sections before editing", [this]()
	{
		FMovieSceneNumericChannelDescriptor FloatChannel;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, FloatSection.Get(), FloatChannel))
		{
			return;
		}
		FMovieSceneNumericChannelDescriptor DoubleChannel;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, DoubleSection.Get(), DoubleChannel))
		{
			return;
		}
		using namespace UE::SequencerScripting::Tests;
		auto ExpectError = [this](const TCHAR* What, const TCHAR* Text, TFunctionRef<void()> Call)
		{
			TestTrue(What, IsSingleError(CaptureScriptErrors(Call), Text));
		};
		ExpectError(TEXT("Null section"), TEXT("Cannot get numeric channels from an invalid section"), [this]()
		{
			TestTrue(TEXT("Null section result"), UMovieSceneSectionExtensions::GetNumericChannels(nullptr).IsEmpty());
		});
		ExpectError(TEXT("Wrong numeric type"), TEXT("A float numeric channel is required"), [this, &DoubleChannel]()
		{
			TestEqual(TEXT("Wrong numeric type result"), UMovieSceneSectionExtensions::AddFloatKey(DoubleChannel, 1, 1.f).KeyHandleId, uint32(0));
		});
		ExpectError(TEXT("Invalid channel"), TEXT("The numeric channel's section is no longer valid"), [this]()
		{
			TestEqual(TEXT("Invalid channel result"), UMovieSceneSectionExtensions::AddFloatKey({}, 1, 1.f).KeyHandleId, uint32(0));
		});
		FMovieSceneNumericChannelDescriptor WrongIndex = FloatChannel;
		WrongIndex.ChannelIndex += 100;
		ExpectError(TEXT("Wrong entry index"), TEXT("The numeric channel is no longer present in its section"), [this, &WrongIndex]()
		{
			TestEqual(TEXT("Wrong entry index result"), UMovieSceneSectionExtensions::AddFloatKey(WrongIndex, 1, 1.f).KeyHandleId, uint32(0));
		});
		FMovieSceneNumericChannelDescriptor WrongName = FloatChannel;
		WrongName.ChannelName = "AnotherChannel";
		ExpectError(TEXT("Wrong channel name"), TEXT("The numeric channel name is missing or ambiguous in its section"), [this, &WrongName]()
		{
			TestEqual(TEXT("Wrong channel name result"), UMovieSceneSectionExtensions::AddFloatKey(WrongName, 1, 1.f).KeyHandleId, uint32(0));
		});
		FloatSection->SetIsLocked(true);
		ExpectError(TEXT("Locked section blocks key"), TEXT("The owning section is locked and read-only"), [this, &FloatChannel]()
		{
			TestEqual(TEXT("Locked key result"), UMovieSceneSectionExtensions::AddFloatKey(FloatChannel, 1, 1.f).KeyHandleId, uint32(0));
		});
		ExpectError(TEXT("Locked section blocks default"), TEXT("The owning section is locked and read-only"), [&FloatChannel]()
		{
			UMovieSceneSectionExtensions::SetFloatDefault(FloatChannel, 2.f);
		});
		TestTrue(TEXT("Locked section still readable"), UMovieSceneSectionExtensions::GetKeys(FloatChannel).IsEmpty());
		TestFalse(TEXT("Default unchanged"), UMovieSceneSectionExtensions::HasDefault(FloatChannel));
		FloatSection->SetIsLocked(false);
	});

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("rejects hidden asset discovery and writes") : TEXT("allows read-only asset discovery but rejects writes"), [this, bHidden]()
		{
			UE::SequencerScripting::Tests::FNumericChannelAssetFixture Restricted;
			FMovieSceneNumericChannelDescriptor Channel;
			if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, Restricted.Section.Get(), Channel))
			{
				return;
			}
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? IAssetTools::Get().GetFolderPermissionList()
				: IAssetTools::Get().GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
			using namespace UE::SequencerScripting::Tests;
			const TCHAR* Diagnostic = bHidden ? TEXT("The owning asset is not visible in this editor") : TEXT("The owning asset is read-only in this editor");
			const TArray<FString> ReadErrors = CaptureScriptErrors([&]()
			{
				TestEqual(TEXT("Discoverable channels"), UMovieSceneSectionExtensions::GetNumericChannels(Restricted.Section.Get()).Num(), bHidden ? 0 : 1);
			});
			TestEqual(TEXT("Read errors"), ReadErrors.Num(), bHidden ? 1 : 0);
			TestTrue(TEXT("Hidden read diagnostic"), AllErrorsContain(ReadErrors, Diagnostic));
			const TArray<FString> WriteErrors = CaptureScriptErrors([&]()
			{
				TestEqual(TEXT("Blocked key"), UMovieSceneSectionExtensions::AddFloatKey(Channel, 1, 1.f).KeyHandleId, uint32(0));
			});
			TestTrue(TEXT("Write error"), IsSingleError(WriteErrors, Diagnostic));
			TestFalse(TEXT("Denied writes leave package clean"), Restricted.Package->IsDirty());
		});
	}

	It("records key and default changes in a caller-owned undo transaction", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		// Keeps the original undo buffer referenced while the guard swaps it out.
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		FMovieSceneNumericChannelDescriptor Channel;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, FloatSection.Get(), Channel))
		{
			return;
		}
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneSectionExtensionsTests", "EditNumeric", "Edit numeric channel"));
			UMovieSceneSectionExtensions::AddFloatKey(Channel, 12, 3.f);
			UMovieSceneSectionExtensions::SetFloatDefault(Channel, 7.f);
		}
		const TArray<FMovieSceneNumericKeyDescriptor> AddedKeys = UMovieSceneSectionExtensions::GetKeys(Channel);
		if (!TestEqual(TEXT("Key added"), AddedKeys.Num(), 1))
		{
			return;
		}
		TestEqual(TEXT("Added key frame"), UMovieSceneSectionExtensions::GetKeyTime(Channel, AddedKeys[0]).GetFrame().Value, 12);
		TestEqual(TEXT("Added key value"), UMovieSceneSectionExtensions::GetFloatKeyValue(Channel, AddedKeys[0]), 3.f);
		TestEqual(TEXT("Added default"), UMovieSceneSectionExtensions::GetFloatDefault(Channel), 7.f);
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestTrue(TEXT("Key undone"), UMovieSceneSectionExtensions::GetKeys(Channel).IsEmpty());
		TestFalse(TEXT("Default undone"), UMovieSceneSectionExtensions::HasDefault(Channel));
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		const TArray<FMovieSceneNumericKeyDescriptor> RedoneKeys = UMovieSceneSectionExtensions::GetKeys(Channel);
		if (TestEqual(TEXT("Key redone"), RedoneKeys.Num(), 1))
		{
			TestEqual(TEXT("Redone key frame"), UMovieSceneSectionExtensions::GetKeyTime(Channel, RedoneKeys[0]).GetFrame().Value, 12);
			TestEqual(TEXT("Redone key value"), UMovieSceneSectionExtensions::GetFloatKeyValue(Channel, RedoneKeys[0]), 3.f);
		}
		TestEqual(TEXT("Default redone"), UMovieSceneSectionExtensions::GetFloatDefault(Channel), 7.f);
	});

	It("reads and toggles show curve through descriptors", [this]()
	{
		FMovieSceneNumericChannelDescriptor FloatChannel;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, FloatSection.Get(), FloatChannel))
		{
			return;
		}
		FMovieSceneNumericChannelDescriptor DoubleChannel;
		if (!UE::SequencerScripting::Tests::FindFirstNumericChannel(*this, DoubleSection.Get(), DoubleChannel))
		{
			return;
		}
		TestFalse(TEXT("Float curve starts hidden"), UMovieSceneSectionExtensions::GetShowCurve(FloatChannel));
		TestFalse(TEXT("Double curve starts hidden"), UMovieSceneSectionExtensions::GetShowCurve(DoubleChannel));
		UMovieSceneSectionExtensions::SetShowCurve(FloatChannel, true);
		UMovieSceneSectionExtensions::SetShowCurve(DoubleChannel, true);
		TestTrue(TEXT("Float curve shown"), FloatSection->GetChannel().GetShowCurve());
		TestTrue(TEXT("Double curve shown"), DoubleSection->GetChannel().GetShowCurve());
		TestTrue(TEXT("Float getter reads the flag"), UMovieSceneSectionExtensions::GetShowCurve(FloatChannel));
		TestTrue(TEXT("Double getter reads the flag"), UMovieSceneSectionExtensions::GetShowCurve(DoubleChannel));
	});
}

#endif
