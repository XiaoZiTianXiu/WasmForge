// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneSectionExtensions.h"
#include "ExtensionLibraries/SequencerScriptingRangeExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraShakeBase.h"
#include "Channels/MovieSceneCameraShakeSourceTriggerChannel.h"
#include "Channels/MovieSceneChannel.h"
#include "Channels/MovieSceneChannelData.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/SparseArray.h"
#include "Containers/UnrealString.h"
#include "Curves/KeyHandle.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Editor/EditorEngine.h"
#include "Editor/TransBuffer.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "IAssetTools.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/DefinePrivateMemberPtr.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "MovieSceneScriptingChannel.h"
#include "ScopedTransaction.h"
#include "Sections/MovieSceneCameraShakeSourceTriggerSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Sections/MovieSceneParameterSection.h"
#include "SequencerScriptingAccess.h"
#include "SequencerScriptingChannelTestUtilities.h"
#include "SequencerScriptingRange.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tracks/MovieSceneCameraShakeSourceTriggerTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::SequencerScripting::Tests
{
	TArray<TSharedPtr<FJsonValue>> ParseChannelKeys(const FString& Json)
	{
		TArray<TSharedPtr<FJsonValue>> Keys;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		FJsonSerializer::Deserialize(Reader, Keys);
		return Keys;
	}

	using FFloatChannelImpl = TMovieSceneScriptingChannel<FMovieSceneFloatChannel, UMovieSceneScriptingKey, float>;

	class FRejectAllReferenceFilter final : public IAssetReferenceFilter
	{
	public:
		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason = nullptr) const override
		{
			if (OutOptionalFailureReason)
			{
				*OutOptionalFailureReason = FText::FromString(TEXT("Rejected for channel test"));
			}
			return false;
		}
	};

	/** A Blueprint camera shake in a folder of its own, so a test can hide the folder or refuse references to it. */
	struct FBlueprintShakeFixture
	{
		FBlueprintShakeFixture()
			: Owner(*FGuid::NewGuid().ToString())
			, FolderPath(FString::Printf(TEXT("/Game/Automation/CameraShakePermissions/%s"), *Owner.ToString()))
		{
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Shake"))));
			Blueprint.Reset(FKismetEditorUtilities::CreateBlueprint(UCameraShakeBase::StaticClass(), Package.Get(), TEXT("Shake"),
				BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass()));
		}

		~FBlueprintShakeFixture()
		{
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
			Blueprint->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		}

		FName Owner;
		FString FolderPath;
		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<UBlueprint> Blueprint;
	};
}

// The key handle table has no public way to report how much storage it holds
UE_DEFINE_PRIVATE_MEMBER_PTR(FKeyHandleLookupTable*, GChannelDataKeyHandlesPtr, FMovieSceneChannelData, KeyHandles);
UE_DEFINE_PRIVATE_MEMBER_PTR(TSparseArray<FKeyHandle>, GLookupTableHandlesPtr, FKeyHandleLookupTable, KeyHandles);
UE_DEFINE_PRIVATE_MEMBER_PTR((TMap<FKeyHandle, int32>), GLookupTableIndicesPtr, FKeyHandleLookupTable, KeyHandlesToIndices);

BEGIN_DEFINE_SPEC(FMovieSceneChannelScriptingSpec, "AI.Sequencer.MovieSceneChannelScripting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	UMovieScene::FIsTrackClassAllowedEvent PreviousClassFilter;
END_DEFINE_SPEC(FMovieSceneChannelScriptingSpec)

void FMovieSceneChannelScriptingSpec::Define()
{
	BeforeEach([this]()
	{
		// A project's track class filter must not make track creation fail underneath the specs.
		PreviousClassFilter = UMovieScene::IsTrackClassAllowedEvent;
		UMovieScene::IsTrackClassAllowedEvent.BindLambda([](UClass*)
		{
			return true;
		});
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
		Sequence->GetMovieScene()->SetDisplayRate(FFrameRate(24, 1));
		Sequence->GetMovieScene()->SetTickResolutionDirectly(FFrameRate(24000, 1));
	});

	AfterEach([this]()
	{
		Sequence.Reset();
		UMovieScene::IsTrackClassAllowedEvent = PreviousClassFilter;
	});

	Describe("Camera shake source trigger channel", [this]()
	{
		It("is listed, snapshots its keys and removes them", [this]()
		{
			UMovieSceneCameraShakeSourceTriggerTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneCameraShakeSourceTriggerTrack>();
			UMovieSceneSection* Section = Track->CreateNewSection();
			Track->AddSection(*Section);
			FMovieSceneCameraShakeSourceTrigger Trigger(UCameraShakeBase::StaticClass());
			Trigger.PlayScale = 2.f;
			Section->GetChannelProxy().GetChannel<FMovieSceneCameraShakeSourceTriggerChannel>(0)->GetData().AddKey(FFrameNumber(10000), Trigger);

			const TArray<UMovieSceneScriptingChannel*> Channels = UMovieSceneSectionExtensions::GetAllChannels(Section);
			if (!TestEqual(TEXT("One scripting channel"), Channels.Num(), 1))
			{
				return;
			}
			TestEqual(TEXT("Trigger wrapper"), Channels[0]->GetClass()->GetName(), FString(TEXT("MovieSceneScriptingCameraShakeSourceTriggerChannel")));
			TestEqual(TEXT("One key"), Channels[0]->GetKeys().Num(), 1);

			const TArray<TSharedPtr<FJsonValue>> Keys = UE::SequencerScripting::Tests::ParseChannelKeys(UMovieSceneSectionExtensions::GetChannelKeys(Section, NAME_None));
			if (TestEqual(TEXT("One key snapshot"), Keys.Num(), 1))
			{
				const TSharedPtr<FJsonObject> Value = Keys[0]->AsObject()->GetObjectField(TEXT("value"));
				TestEqual(TEXT("Display frame"), Keys[0]->AsObject()->GetIntegerField(TEXT("frame")), 10);
				TestEqual(TEXT("Shake class"), Value->GetStringField(TEXT("shakeClass")), UCameraShakeBase::StaticClass()->GetPathName());
				TestEqual(TEXT("Play scale"), Value->GetNumberField(TEXT("playScale")), 2.0);
				TestEqual(TEXT("Play space"), Value->GetStringField(TEXT("playSpace")), FString(TEXT("CameraLocal")));
			}

			TestTrue(TEXT("Key removed"), UMovieSceneSectionExtensions::RemoveChannelKeyAtFrame(Section, NAME_None, 10));
			TestEqual(TEXT("No keys left"), Channels[0]->GetKeys().Num(), 0);
		});

		It("lists a native shake class while the asset folder permissions hide native types", [this]()
		{
			UMovieSceneCameraShakeSourceTriggerTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneCameraShakeSourceTriggerTrack>();
			UMovieSceneSection* Section = Track->CreateNewSection();
			Track->AddSection(*Section);
			Section->GetChannelProxy().GetChannel<FMovieSceneCameraShakeSourceTriggerChannel>(0)->GetData().AddKey(FFrameNumber(0),
				FMovieSceneCameraShakeSourceTrigger(UCameraShakeBase::StaticClass()));

			const FName Owner(*FGuid::NewGuid().ToString());
			IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Owner, TEXT("/Script"));
			ON_SCOPE_EXIT
			{
				IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
			};
			FString Snapshot;
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([Section, &Snapshot]()
			{
				Snapshot = UMovieSceneSectionExtensions::GetChannelKeys(Section, NAME_None);
			});
			TestTrue(TEXT("Listing a native shake class raises nothing"), Errors.IsEmpty());
			const TArray<TSharedPtr<FJsonValue>> Keys = UE::SequencerScripting::Tests::ParseChannelKeys(Snapshot);
			if (TestEqual(TEXT("One key snapshot"), Keys.Num(), 1))
			{
				const TSharedPtr<FJsonObject> Key = Keys[0].IsValid() ? Keys[0]->AsObject() : nullptr;
				const TSharedPtr<FJsonObject>* Value = nullptr;
				const bool bHasValue = Key.IsValid() && Key->TryGetObjectField(TEXT("value"), Value) && Value && Value->IsValid();
				TestTrue(TEXT("The key snapshot has a value object"), bHasValue);
				if (bHasValue && Value)
				{
					TestEqual(TEXT("Native shake class"), (*Value)->GetStringField(TEXT("shakeClass")), UCameraShakeBase::StaticClass()->GetPathName());
				}
			}
		});

		It("only lets a script reference a shake class the editor's pickers would offer", [this]()
		{
			using namespace UE::SequencerScripting::Tests;
			UMovieSceneCameraShakeSourceTriggerTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneCameraShakeSourceTriggerTrack>();
			UMovieSceneSection* Section = Track->CreateNewSection();
			Track->AddSection(*Section);
			FBlueprintShakeFixture Shake;
			UClass* ShakeClass = Shake.Blueprint->GeneratedClass;
			if (!TestNotNull(TEXT("Blueprint shake class"), ShakeClass))
			{
				return;
			}

			TArray<FString> Errors = CaptureScriptErrors([Section, ShakeClass]()
			{
				UE::SequencerScripting::CheckAssetReferenceForScripting(Section, nullptr);
				UE::SequencerScripting::CheckAssetReferenceForScripting(Section, UCameraShakeBase::StaticClass());
				UE::SequencerScripting::CheckAssetReferenceForScripting(Section, ShakeClass);
			});
			TestTrue(TEXT("Null, native and visible classes pass"), Errors.IsEmpty());

			IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Shake.Owner, Shake.FolderPath);
			Errors = CaptureScriptErrors([Section, ShakeClass]()
			{
				UE::SequencerScripting::CheckAssetReferenceForScripting(Section, ShakeClass);
			});
			TestTrue(TEXT("Hidden class rejected"), IsSingleError(Errors, TEXT("is not visible in this editor")));

			// A key that already triggers a hidden shake does not reveal the class through its value or the key snapshot.
			Section->GetChannelProxy().GetChannel<FMovieSceneCameraShakeSourceTriggerChannel>(0)->GetData().AddKey(FFrameNumber(0), FMovieSceneCameraShakeSourceTrigger(ShakeClass));
			const TArray<UMovieSceneScriptingChannel*> Channels = UMovieSceneSectionExtensions::GetAllChannels(Section);
			const TArray<UMovieSceneScriptingKey*> Keys = Channels.Num() == 1 ? Channels[0]->GetKeys() : TArray<UMovieSceneScriptingKey*>();
			if (TestEqual(TEXT("One key"), Keys.Num(), 1))
			{
				UFunction* GetValueFunction = Keys[0]->FindFunction(TEXT("GetValue"));
				if (TestNotNull(TEXT("GetValue"), GetValueFunction))
				{
					TArray<uint8> Params;
					Params.SetNumZeroed(GetValueFunction->ParmsSize);
					GetValueFunction->InitializeStruct(Params.GetData());
					Errors = CaptureScriptErrors([&Keys, GetValueFunction, &Params]()
					{
						Keys[0]->ProcessEvent(GetValueFunction, Params.GetData());
					});
					const FMovieSceneCameraShakeSourceTrigger* Value = GetValueFunction->GetReturnProperty()->ContainerPtrToValuePtr<FMovieSceneCameraShakeSourceTrigger>(Params.GetData());
					TestTrue(TEXT("Hidden class value rejected"), IsSingleError(Errors, TEXT("shake class of this key is not visible")));
					TestNull(TEXT("Hidden class not returned"), Value->ShakeClass.Get());
					GetValueFunction->DestroyStruct(Params.GetData());
				}
				const TArray<TSharedPtr<FJsonValue>> Snapshot = ParseChannelKeys(UMovieSceneSectionExtensions::GetChannelKeys(Section, NAME_None));
				if (TestEqual(TEXT("One key snapshot"), Snapshot.Num(), 1))
				{
					TestEqual(TEXT("Hidden class masked in snapshot"), Snapshot[0]->AsObject()->GetObjectField(TEXT("value"))->GetStringField(TEXT("shakeClass")), FString(TEXT("<inaccessible asset>")));
				}
			}
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Shake.Owner);

			const UEditorEngine::FOnMakeAssetReferenceFilter OriginalFilter = GEditor->OnMakeAssetReferenceFilter();
			GEditor->OnMakeAssetReferenceFilter().BindLambda([](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
			{
				return MakeShared<FRejectAllReferenceFilter>();
			});
			Errors = CaptureScriptErrors([Section, ShakeClass]()
			{
				UE::SequencerScripting::CheckAssetReferenceForScripting(Section, ShakeClass);
				UE::SequencerScripting::CheckAssetReferenceForScripting(Section, UCameraShakeBase::StaticClass());
			});
			GEditor->OnMakeAssetReferenceFilter() = OriginalFilter;
			TestTrue(TEXT("Refused reference rejected, native class still passes"), IsSingleError(Errors, TEXT("Rejected for channel test")));
		});
	});

	Describe("Scripting ranges", [this]()
	{
		It("reads a range built in script as display rate frames when evaluating keys", [this]()
		{
			UMovieSceneFloatTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneFloatTrack>();
			UMovieSceneFloatSection* Section = CastChecked<UMovieSceneFloatSection>(Track->CreateNewSection());
			Track->AddSection(*Section);
			UMovieSceneSectionExtensions::SetRange(Section, 0, 100);
			FMovieSceneFloatChannel& Channel = Section->GetChannel();
			Channel.AddLinearKey(FFrameNumber(0), 0.f);
			Channel.AddLinearKey(FFrameNumber(100000), 100.f);

			FSequencerScriptingRange ScriptRange;
			TestFalse(TEXT("A range built in script has no frame rate"), ScriptRange.HasFrameRate());
			USequencerScriptingRangeExtensions::SetStartFrame(ScriptRange, 45);
			USequencerScriptingRangeExtensions::SetEndFrame(ScriptRange, 46);

			const TMovieSceneChannelHandle<FMovieSceneFloatChannel> Handle = Section->GetChannelProxy().MakeHandle<FMovieSceneFloatChannel>(0);
			const TArray<float> Values = UE::SequencerScripting::Tests::FFloatChannelImpl::EvaluateKeysInChannel(Handle, Sequence.Get(), ScriptRange, FFrameRate(24, 1));
			if (TestEqual(TEXT("One sample per display frame"), Values.Num(), 1))
			{
				// Display frame 45 is tick 45000, so the linear 0-100 ramp over 100000 ticks reads 45.
				TestEqual(TEXT("Sampled at display frame 45"), Values[0], 45.f, 0.01f);
			}
		});

		It("keeps the frame rate of a computed range when transforming keys in display rate", [this]()
		{
			UMovieSceneFloatTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneFloatTrack>();
			UMovieSceneFloatSection* Section = CastChecked<UMovieSceneFloatSection>(Track->CreateNewSection());
			Track->AddSection(*Section);
			UMovieSceneSectionExtensions::SetRange(Section, 0, 100);
			FMovieSceneFloatChannel& Channel = Section->GetChannel();
			Channel.AddConstantKey(FFrameNumber(10000), 1.f);
			Channel.AddConstantKey(FFrameNumber(20000), 2.f);

			const TMovieSceneChannelHandle<FMovieSceneFloatChannel> Handle = Section->GetChannelProxy().MakeHandle<FMovieSceneFloatChannel>(0);
			const FSequencerScriptingRange TickRange = FSequencerScriptingRange::FromNative(Channel.ComputeEffectiveRange(), FFrameRate(24000, 1));
			UE::SequencerScripting::Tests::FFloatChannelImpl::TransformKeysInChannel(Handle, Sequence.Get(), Section, FFrameNumber(5), 1.0, FFrameNumber(0), TickRange, EMovieSceneTimeUnit::DisplayRate);

			const TArrayView<const FFrameNumber> Times = Channel.GetData().GetTimes();
			if (TestEqual(TEXT("Both keys kept"), Times.Num(), 2))
			{
				// Five display frames are 5000 ticks; both keys are inside the computed range, so both move.
				TestEqual(TEXT("First key moved"), Times[0].Value, 15000);
				TestEqual(TEXT("Second key moved"), Times[1].Value, 25000);
			}
		});

		It("moves no keys for an empty range", [this]()
		{
			UMovieSceneFloatTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneFloatTrack>();
			UMovieSceneFloatSection* Section = CastChecked<UMovieSceneFloatSection>(Track->CreateNewSection());
			Track->AddSection(*Section);
			UMovieSceneSectionExtensions::SetRange(Section, 0, 100);
			FMovieSceneFloatChannel& Channel = Section->GetChannel();
			Channel.AddConstantKey(FFrameNumber(10000), 1.f);

			FSequencerScriptingRange EmptyRange;
			USequencerScriptingRangeExtensions::SetStartFrame(EmptyRange, 20);
			USequencerScriptingRangeExtensions::SetEndFrame(EmptyRange, 20);

			const TMovieSceneChannelHandle<FMovieSceneFloatChannel> Handle = Section->GetChannelProxy().MakeHandle<FMovieSceneFloatChannel>(0);
			UE::SequencerScripting::Tests::FFloatChannelImpl::TransformKeysInChannel(Handle, Sequence.Get(), Section, FFrameNumber(5), 1.0, FFrameNumber(0), EmptyRange, EMovieSceneTimeUnit::DisplayRate);

			const TArrayView<const FFrameNumber> Times = Channel.GetData().GetTimes();
			if (TestEqual(TEXT("Key kept"), Times.Num(), 1))
			{
				TestEqual(TEXT("Key not moved"), Times[0].Value, 10000);
			}
		});

		It("converts seconds only for ranges with a frame rate", [this]()
		{
			FSequencerScriptingRange ScriptRange;
			TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&ScriptRange]()
			{
				USequencerScriptingRangeExtensions::GetStartSeconds(ScriptRange);
				USequencerScriptingRangeExtensions::GetEndSeconds(ScriptRange);
			});
			TestEqual(TEXT("Seconds need a frame rate"), Errors.Num(), 2);
			TestTrue(TEXT("Frame rate errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("has no frame rate")));

			USequencerScriptingRangeExtensions::SetStartSeconds(ScriptRange, 1.5f);
			USequencerScriptingRangeExtensions::SetEndSeconds(ScriptRange, 2.f);
			TestTrue(TEXT("Seconds give the range a frame rate"), ScriptRange.HasFrameRate());
			TestEqual(TEXT("Start seconds round trip"), USequencerScriptingRangeExtensions::GetStartSeconds(ScriptRange), 1.5f, 0.0001f);
			TestEqual(TEXT("End seconds round trip"), USequencerScriptingRangeExtensions::GetEndSeconds(ScriptRange), 2.f, 0.0001f);
		});
	});

	Describe("Parameter section keys", [this]()
	{
		It("records a new parameter key in the caller's transaction and refuses keys on a locked section", [this]()
		{
			if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
			{
				return;
			}
			UMovieSceneParameterSection* Section = NewObject<UMovieSceneParameterSection>(Sequence->GetMovieScene(), NAME_None, RF_Transactional);

			Section->SetIsLocked(true);
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([Section]()
			{
				Section->AddScalarParameterKey(TEXT("Locked"), FFrameNumber(0), 1.f);
			});
			TestTrue(TEXT("Locked section raises"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("locked or read-only section")));
			TSet<FName> Names;
			Section->GetParameterNames(Names);
			TestTrue(TEXT("No key on a locked section"), Names.IsEmpty());

			AddExpectedMessagePlain(TEXT("Cannot add a parameter key to locked or read-only section"), ELogVerbosity::Warning);
			Section->AddScalarParameterKey(TEXT("Native"), FFrameNumber(0), 1.f);
			Section->GetParameterNames(Names);
			TestTrue(TEXT("No key from a native caller on a locked section"), Names.IsEmpty());
			Section->SetIsLocked(false);

			// Keeps the original undo buffer referenced while the guard swaps it out.
			const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
			const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
			TestBuffer->Initialize(1024 * 1024);
			TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
			{
				FScopedTransaction Transaction(NSLOCTEXT("MovieSceneChannelScriptingTests", "AddParameterKey", "Add parameter key"));
				Section->AddScalarParameterKey(TEXT("Opacity"), FFrameNumber(0), 0.5f);
			}
			Names.Reset();
			Section->GetParameterNames(Names);
			TestTrue(TEXT("Key added"), Names.Contains(TEXT("Opacity")));
			TestEqual(TEXT("Proxy has the added channel"), Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>().Num(), 1);
			TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
			Names.Reset();
			Section->GetParameterNames(Names);
			TestFalse(TEXT("Key undone"), Names.Contains(TEXT("Opacity")));
			// Undo reloads the section, which rebuilds its channel proxy from the restored arrays.
			TestEqual(TEXT("Proxy rebuilt on undo"), Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>().Num(), 0);
		});
	});

	Describe("Key wrappers", [this]()
	{
		It("replaces the key already at the frame a key's time is set to", [this]()
		{
			using namespace UE::SequencerScripting::Tests;
			UMovieSceneFloatSection* Section = AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(Sequence->GetMovieScene());
			if (!TestNotNull(TEXT("Section"), Section))
			{
				return;
			}
			UMovieSceneScriptingChannel* Channel = UMovieSceneSectionExtensions::GetChannel(Section, OnlyChannelName(Section));
			if (!TestNotNull(TEXT("Scripting channel"), Channel))
			{
				return;
			}
			UMovieSceneScriptingKey* KeyA = Cast<UMovieSceneScriptingKey>(CallReflected(Channel, TEXT("AddKey"), { { "InTime", FrameText(10) }, { "NewValue", TEXT("1") } }));
			UMovieSceneScriptingKey* KeyB = Cast<UMovieSceneScriptingKey>(CallReflected(Channel, TEXT("AddKey"), { { "InTime", FrameText(20) }, { "NewValue", TEXT("2") } }));
			if (!TestNotNull(TEXT("Key A"), KeyA) || !TestNotNull(TEXT("Key B"), KeyB))
			{
				return;
			}

			const TArray<FString> Errors = CaptureScriptErrors([KeyA]()
			{
				CallReflected(KeyA, TEXT("SetTime"), { { "NewFrameNumber", FrameText(20) } });
				// Setting a key onto the frame it already occupies must not delete it.
				CallReflected(KeyA, TEXT("SetTime"), { { "NewFrameNumber", FrameText(20) } });
			});
			TestTrue(TEXT("SetTime raises nothing"), Errors.IsEmpty());

			TMovieSceneChannelData<FMovieSceneFloatValue> Data = Section->GetChannel().GetData();
			if (TestEqual(TEXT("One key left at the frame"), Data.GetTimes().Num(), 1))
			{
				TestEqual(TEXT("Key at frame 20"), Data.GetTimes()[0].Value, 20000);
				TestEqual(TEXT("Moved key keeps its value"), Data.GetValues()[0].Value, 1.f);
				TestEqual(TEXT("Moved key keeps its handle"), Data.GetIndex(KeyA->KeyHandle), 0);
				TestEqual(TEXT("Replaced key is gone"), Data.GetIndex(KeyB->KeyHandle), static_cast<int32>(INDEX_NONE));
			}
		});

		It("leaves the channel alone when the time of a removed key is set", [this]()
		{
			using namespace UE::SequencerScripting::Tests;
			UMovieSceneFloatSection* Section = AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(Sequence->GetMovieScene());
			if (!TestNotNull(TEXT("Section"), Section))
			{
				return;
			}
			UMovieSceneScriptingChannel* Channel = UMovieSceneSectionExtensions::GetChannel(Section, OnlyChannelName(Section));
			if (!TestNotNull(TEXT("Scripting channel"), Channel))
			{
				return;
			}
			UObject* KeyA = CallReflected(Channel, TEXT("AddKey"), { { "InTime", FrameText(10) }, { "NewValue", TEXT("1") } });
			UObject* KeyB = CallReflected(Channel, TEXT("AddKey"), { { "InTime", FrameText(20) }, { "NewValue", TEXT("2") } });
			if (!TestNotNull(TEXT("Key A"), KeyA) || !TestNotNull(TEXT("Key B"), KeyB))
			{
				return;
			}
			CallReflected(Channel, TEXT("RemoveKey"), {}, { { "Key", KeyA } });

			const TArray<FString> Errors = CaptureScriptErrors([KeyA]()
			{
				CallReflected(KeyA, TEXT("SetTime"), { { "NewFrameNumber", FrameText(20) } });
			});
			TestTrue(TEXT("Removed key diagnostic"), IsSingleError(Errors, TEXT("The key is no longer present in this channel")));

			TMovieSceneChannelData<FMovieSceneFloatValue> Data = Section->GetChannel().GetData();
			if (TestEqual(TEXT("Other key kept"), Data.GetTimes().Num(), 1))
			{
				TestEqual(TEXT("Other key not moved"), Data.GetTimes()[0].Value, 20000);
				TestEqual(TEXT("Other key keeps its value"), Data.GetValues()[0].Value, 2.f);
			}
		});

		It("keeps key handles on their keys when a transform reverses key order", [this]()
		{
			UMovieSceneFloatSection* Section = UE::SequencerScripting::Tests::AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(Sequence->GetMovieScene());
			if (!TestNotNull(TEXT("Section"), Section))
			{
				return;
			}
			FMovieSceneFloatChannel& Channel = Section->GetChannel();
			const FKeyHandle HandleA = Channel.GetData().GetHandle(Channel.AddConstantKey(FFrameNumber(10000), 1.f));
			const FKeyHandle HandleB = Channel.GetData().GetHandle(Channel.AddConstantKey(FFrameNumber(20000), 2.f));

			const TMovieSceneChannelHandle<FMovieSceneFloatChannel> Handle = Section->GetChannelProxy().MakeHandle<FMovieSceneFloatChannel>(0);
			UE::SequencerScripting::Tests::FFloatChannelImpl::TransformKeysInChannel(Handle, Sequence.Get(), Section, FFrameNumber(0), -1.0, FFrameNumber(15000), FSequencerScriptingRange(), EMovieSceneTimeUnit::TickResolution);

			TMovieSceneChannelData<FMovieSceneFloatValue> Data = Channel.GetData();
			const int32 IndexA = Data.GetIndex(HandleA);
			const int32 IndexB = Data.GetIndex(HandleB);
			if (TestEqual(TEXT("Both keys kept"), Data.GetTimes().Num(), 2) && TestTrue(TEXT("Both handles resolve"), IndexA != INDEX_NONE && IndexB != INDEX_NONE))
			{
				TestEqual(TEXT("Key A mirrored to 20000"), Data.GetTimes()[IndexA].Value, 20000);
				TestEqual(TEXT("Key A keeps its value"), Data.GetValues()[IndexA].Value, 1.f);
				TestEqual(TEXT("Key B mirrored to 10000"), Data.GetTimes()[IndexB].Value, 10000);
				TestEqual(TEXT("Key B keeps its value"), Data.GetValues()[IndexB].Value, 2.f);
			}
		});

		It("keeps keys sorted when a range-limited transform moves a key past others", [this]()
		{
			UMovieSceneFloatSection* Section = UE::SequencerScripting::Tests::AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(Sequence->GetMovieScene());
			if (!TestNotNull(TEXT("Section"), Section))
			{
				return;
			}
			FMovieSceneFloatChannel& Channel = Section->GetChannel();
			TArray<FKeyHandle> Handles;
			for (int32 KeyIndex = 0; KeyIndex < 3; ++KeyIndex)
			{
				Handles.Add(Channel.GetData().GetHandle(Channel.AddConstantKey(FFrameNumber(KeyIndex * 10000), static_cast<float>(KeyIndex))));
			}

			FSequencerScriptingRange FirstKeyOnly;
			USequencerScriptingRangeExtensions::SetStartFrame(FirstKeyOnly, 0);
			USequencerScriptingRangeExtensions::SetEndFrame(FirstKeyOnly, 5000);
			const TMovieSceneChannelHandle<FMovieSceneFloatChannel> Handle = Section->GetChannelProxy().MakeHandle<FMovieSceneFloatChannel>(0);
			UE::SequencerScripting::Tests::FFloatChannelImpl::TransformKeysInChannel(Handle, Sequence.Get(), Section, FFrameNumber(25000), 1.0, FFrameNumber(0), FirstKeyOnly, EMovieSceneTimeUnit::TickResolution);

			TMovieSceneChannelData<FMovieSceneFloatValue> Data = Channel.GetData();
			if (!TestEqual(TEXT("All keys kept"), Data.GetTimes().Num(), 3))
			{
				return;
			}
			const TArray<int32> Times = { Data.GetTimes()[0].Value, Data.GetTimes()[1].Value, Data.GetTimes()[2].Value };
			TestEqual(TEXT("Keys sorted after the transform"), Times, TArray<int32>({ 10000, 20000, 25000 }));
			const int32 ExpectedIndices[] = { 2, 0, 1 };
			for (int32 KeyIndex = 0; KeyIndex < 3; ++KeyIndex)
			{
				const int32 Index = Data.GetIndex(Handles[KeyIndex]);
				if (TestEqual(FString::Printf(TEXT("Handle %d follows its key"), KeyIndex), Index, ExpectedIndices[KeyIndex]))
				{
					TestEqual(FString::Printf(TEXT("Key %d keeps its value"), KeyIndex), Data.GetValues()[Index].Value, static_cast<float>(KeyIndex));
				}
			}
		});

		It("keeps a key handle on its key when the other keys have no handle yet", [this]()
		{
			UMovieSceneFloatSection* Section = UE::SequencerScripting::Tests::AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(Sequence->GetMovieScene());
			if (!TestNotNull(TEXT("Section"), Section))
			{
				return;
			}
			// A loaded channel allocates key handles on demand, so only the keys a caller asked about have one.
			FMovieSceneFloatChannel& Channel = Section->GetChannel();
			TArray<FFrameNumber> KeyTimes = { FFrameNumber(0), FFrameNumber(10000), FFrameNumber(20000) };
			TArray<FMovieSceneFloatValue> KeyValues = { FMovieSceneFloatValue(0.f), FMovieSceneFloatValue(1.f), FMovieSceneFloatValue(2.f) };
			Channel.SetKeysOnly(KeyTimes, KeyValues);
			const FKeyHandle FirstKeyHandle = Channel.GetData().GetHandle(0);

			FSequencerScriptingRange FirstKeyOnly;
			USequencerScriptingRangeExtensions::SetStartFrame(FirstKeyOnly, 0);
			USequencerScriptingRangeExtensions::SetEndFrame(FirstKeyOnly, 5000);
			const TMovieSceneChannelHandle<FMovieSceneFloatChannel> Handle = Section->GetChannelProxy().MakeHandle<FMovieSceneFloatChannel>(0);
			UE::SequencerScripting::Tests::FFloatChannelImpl::TransformKeysInChannel(Handle, Sequence.Get(), Section, FFrameNumber(25000), 1.0, FFrameNumber(0), FirstKeyOnly, EMovieSceneTimeUnit::TickResolution);

			TMovieSceneChannelData<FMovieSceneFloatValue> Data = Channel.GetData();
			const int32 Index = Data.GetIndex(FirstKeyHandle);
			if (TestEqual(TEXT("Handle follows its key to the end"), Index, 2))
			{
				TestEqual(TEXT("Key moved to 25000"), Data.GetTimes()[Index].Value, 25000);
				TestEqual(TEXT("Key keeps its value"), Data.GetValues()[Index].Value, 0.f);
			}
		});

		It("does not allocate handles for the other keys when a transform re-sorts", [this]()
		{
			UMovieSceneFloatSection* Section = UE::SequencerScripting::Tests::AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(Sequence->GetMovieScene());
			if (!TestNotNull(TEXT("Section"), Section))
			{
				return;
			}
			FMovieSceneFloatChannel& Channel = Section->GetChannel();
			TArray<FFrameNumber> KeyTimes = { FFrameNumber(0), FFrameNumber(10000), FFrameNumber(20000) };
			TArray<FMovieSceneFloatValue> KeyValues = { FMovieSceneFloatValue(0.f), FMovieSceneFloatValue(1.f), FMovieSceneFloatValue(2.f) };
			Channel.SetKeysOnly(KeyTimes, KeyValues);
			const FKeyHandle FirstKeyHandle = Channel.GetData().GetHandle(0);

			FSequencerScriptingRange FirstKeyOnly;
			USequencerScriptingRangeExtensions::SetStartFrame(FirstKeyOnly, 0);
			USequencerScriptingRangeExtensions::SetEndFrame(FirstKeyOnly, 5000);
			const TMovieSceneChannelHandle<FMovieSceneFloatChannel> Handle = Section->GetChannelProxy().MakeHandle<FMovieSceneFloatChannel>(0);
			UE::SequencerScripting::Tests::FFloatChannelImpl::TransformKeysInChannel(Handle, Sequence.Get(), Section, FFrameNumber(25000), 1.0, FFrameNumber(0), FirstKeyOnly, EMovieSceneTimeUnit::TickResolution);

			// Handles come from an increasing counter, so a handle the re-sort kept would be older than one made now
			const FKeyHandle MadeAfterTransform;
			TMovieSceneChannelData<FMovieSceneFloatValue> Data = Channel.GetData();
			TestEqual(TEXT("Handle follows its key to the end"), Data.GetIndex(FirstKeyHandle), 2);
			TestTrue(TEXT("Key at index 0 had no handle kept"), MadeAfterTransform < Data.GetHandle(0));
			TestTrue(TEXT("Key at index 1 had no handle kept"), MadeAfterTransform < Data.GetHandle(1));
		});

		It("keeps the previous order of keys that a re-sorting transform puts on the same time", [this]()
		{
			UMovieSceneFloatSection* Section = UE::SequencerScripting::Tests::AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(Sequence->GetMovieScene());
			if (!TestNotNull(TEXT("Section"), Section))
			{
				return;
			}
			FMovieSceneFloatChannel& Channel = Section->GetChannel();
			TArray<FKeyHandle> Handles;
			for (int32 KeyIndex = 0; KeyIndex < 3; ++KeyIndex)
			{
				Handles.Add(Channel.GetData().GetHandle(Channel.AddConstantKey(FFrameNumber(KeyIndex * 10000), static_cast<float>(KeyIndex))));
			}

			// Moves the last key back onto the first key's time, so the keys need re-sorting and two of them tie
			FSequencerScriptingRange LastKeyOnly;
			USequencerScriptingRangeExtensions::SetStartFrame(LastKeyOnly, 15000);
			USequencerScriptingRangeExtensions::SetEndFrame(LastKeyOnly, 25000);
			const TMovieSceneChannelHandle<FMovieSceneFloatChannel> Handle = Section->GetChannelProxy().MakeHandle<FMovieSceneFloatChannel>(0);
			UE::SequencerScripting::Tests::FFloatChannelImpl::TransformKeysInChannel(Handle, Sequence.Get(), Section, FFrameNumber(-20000), 1.0, FFrameNumber(0), LastKeyOnly, EMovieSceneTimeUnit::TickResolution);

			TMovieSceneChannelData<FMovieSceneFloatValue> Data = Channel.GetData();
			if (!TestEqual(TEXT("All keys kept"), Data.GetTimes().Num(), 3))
			{
				return;
			}
			const TArray<int32> Times = { Data.GetTimes()[0].Value, Data.GetTimes()[1].Value, Data.GetTimes()[2].Value };
			TestEqual(TEXT("Keys sorted after the transform"), Times, TArray<int32>({ 0, 0, 10000 }));
			const int32 ExpectedIndices[] = { 0, 2, 1 };
			for (int32 KeyIndex = 0; KeyIndex < 3; ++KeyIndex)
			{
				const int32 Index = Data.GetIndex(Handles[KeyIndex]);
				if (TestEqual(FString::Printf(TEXT("Handle %d follows its key"), KeyIndex), Index, ExpectedIndices[KeyIndex]))
				{
					TestEqual(FString::Printf(TEXT("Key %d keeps its value"), KeyIndex), Data.GetValues()[Index].Value, static_cast<float>(KeyIndex));
				}
			}
		});

		It("frees the key handle storage that a re-sorting transform needed", [this]()
		{
			UMovieSceneFloatSection* Section = UE::SequencerScripting::Tests::AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(Sequence->GetMovieScene());
			if (!TestNotNull(TEXT("Section"), Section))
			{
				return;
			}
			// Many keys with a single handle, as for a channel loaded from disk that a caller asked about one key of
			constexpr int32 NumTestKeys = 1000;
			FMovieSceneFloatChannel& Channel = Section->GetChannel();
			TArray<FFrameNumber> KeyTimes;
			TArray<FMovieSceneFloatValue> KeyValues;
			for (int32 KeyIndex = 0; KeyIndex < NumTestKeys; ++KeyIndex)
			{
				KeyTimes.Add(FFrameNumber(KeyIndex * 10));
				KeyValues.Add(FMovieSceneFloatValue(static_cast<float>(KeyIndex)));
			}
			Channel.SetKeysOnly(KeyTimes, KeyValues);
			const FKeyHandle SecondKeyHandle = Channel.GetData().GetHandle(1);

			TMovieSceneChannelData<FMovieSceneFloatValue> Data = Channel.GetData();
			FKeyHandleLookupTable* const LookupTable = Data.*GChannelDataKeyHandlesPtr;
			if (!TestNotNull(TEXT("Key handle table"), LookupTable))
			{
				return;
			}
			const SIZE_T HandlesSizeBefore = (LookupTable->*GLookupTableHandlesPtr).GetAllocatedSize();
			const SIZE_T IndicesSizeBefore = (LookupTable->*GLookupTableIndicesPtr).GetAllocatedSize();

			// Moves the first key past all the others, so the second key becomes the first
			FSequencerScriptingRange FirstKeyOnly;
			USequencerScriptingRangeExtensions::SetStartFrame(FirstKeyOnly, 0);
			USequencerScriptingRangeExtensions::SetEndFrame(FirstKeyOnly, 5);
			const TMovieSceneChannelHandle<FMovieSceneFloatChannel> Handle = Section->GetChannelProxy().MakeHandle<FMovieSceneFloatChannel>(0);
			UE::SequencerScripting::Tests::FFloatChannelImpl::TransformKeysInChannel(Handle, Sequence.Get(), Section, FFrameNumber(NumTestKeys * 10), 1.0, FFrameNumber(0), FirstKeyOnly, EMovieSceneTimeUnit::TickResolution);

			TestEqual(TEXT("Handle follows its key to the front"), Data.GetIndex(SecondKeyHandle), 0);
			TestEqual(TEXT("Only the existing handle is in the table"), (LookupTable->*GLookupTableIndicesPtr).Num(), 1);
			const SIZE_T HandlesSizeAfter = (LookupTable->*GLookupTableHandlesPtr).GetAllocatedSize();
			const SIZE_T IndicesSizeAfter = (LookupTable->*GLookupTableIndicesPtr).GetAllocatedSize();
			TestTrue(FString::Printf(TEXT("Handle slots not grown to the key count (%llu bytes before, %llu after)"), static_cast<uint64>(HandlesSizeBefore), static_cast<uint64>(HandlesSizeAfter)), HandlesSizeAfter <= HandlesSizeBefore);
			TestTrue(FString::Printf(TEXT("Handle map not grown to the key count (%llu bytes before, %llu after)"), static_cast<uint64>(IndicesSizeBefore), static_cast<uint64>(IndicesSizeAfter)), IndicesSizeAfter <= IndicesSizeBefore);
		});

		It("tells key handles made between two markers apart from older ones when the handle counter wraps", [this]()
		{
			// Handles from the global counter, in the order they were made
			const FKeyHandle Older;
			const FKeyHandle First;
			const FKeyHandle Between;
			const FKeyHandle Last;
			const FKeyHandle Newer;
			if (!TestTrue(TEXT("Handles increase"), Older < First && First < Between && Between < Last && Last < Newer))
			{
				return;
			}

			TestTrue(TEXT("Handle between the markers"), UE::MovieScene::IsKeyHandleAllocatedBetween(Between, First, Last));
			TestFalse(TEXT("Handle before the markers"), UE::MovieScene::IsKeyHandleAllocatedBetween(Older, First, Last));
			TestFalse(TEXT("Handle after the markers"), UE::MovieScene::IsKeyHandleAllocatedBetween(Newer, First, Last));

			// An existing handle made just before the counter wrapped compares above both markers
			TestFalse(TEXT("Handle made before a wrap ahead of the markers"), UE::MovieScene::IsKeyHandleAllocatedBetween(Newer, Older, First));

			// The counter wrapped between the markers, so Last compares below First, and handles made in between lie above First or below Last
			TestTrue(TEXT("Handle made after First before the wrap"), UE::MovieScene::IsKeyHandleAllocatedBetween(Newer, Last, First));
			TestTrue(TEXT("Handle made after the wrap before Last"), UE::MovieScene::IsKeyHandleAllocatedBetween(Older, Last, First));
			TestFalse(TEXT("Existing handle when the counter wrapped between the markers"), UE::MovieScene::IsKeyHandleAllocatedBetween(Between, Last, First));
		});

		It("does not notify key-deleted listeners when a key's time replaces another key", [this]()
		{
			using namespace UE::SequencerScripting::Tests;
			UMovieSceneFloatSection* Section = AddChannelSection<UMovieSceneFloatSection, UMovieSceneFloatTrack>(Sequence->GetMovieScene());
			if (!TestNotNull(TEXT("Section"), Section))
			{
				return;
			}
			UMovieSceneScriptingChannel* Channel = UMovieSceneSectionExtensions::GetChannel(Section, OnlyChannelName(Section));
			if (!TestNotNull(TEXT("Scripting channel"), Channel))
			{
				return;
			}
			UObject* KeyA = CallReflected(Channel, TEXT("AddKey"), { { "InTime", FrameText(10) }, { "NewValue", TEXT("1") } });
			UObject* KeyB = CallReflected(Channel, TEXT("AddKey"), { { "InTime", FrameText(20) }, { "NewValue", TEXT("2") } });
			if (!TestNotNull(TEXT("Key A"), KeyA) || !TestNotNull(TEXT("Key B"), KeyB))
			{
				return;
			}

			// Listeners such as Control Rig space compensation react to deletes, and SetTime documents itself as a raw edit
			int32 NumDeletedEvents = 0;
			Section->GetChannel().OnKeyDeletedEvent().AddLambda([&NumDeletedEvents](FMovieSceneChannel*, const TArray<FKeyAddOrDeleteEventItem>&)
			{
				++NumDeletedEvents;
			});

			CallReflected(KeyA, TEXT("SetTime"), { { "NewFrameNumber", FrameText(20) } });
			TestEqual(TEXT("Replacing a key sends no delete event"), NumDeletedEvents, 0);
			TestEqual(TEXT("One key left at the frame"), Section->GetChannel().GetNumKeys(), 1);

			CallReflected(Channel, TEXT("RemoveKey"), {}, { { "Key", KeyA } });
			TestEqual(TEXT("Listener still bound after SetTime"), NumDeletedEvents, 1);
			Section->GetChannel().OnKeyDeletedEvent().Clear();
		});
	});
}

#endif
