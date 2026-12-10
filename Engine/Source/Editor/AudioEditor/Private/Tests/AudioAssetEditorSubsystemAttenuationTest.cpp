// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "AudioAssetEditorSubsystem.h"
#include "AudioDevice.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Editor.h"
#include "Factories/SoundCueFactoryNew.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "ObjectTools.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundCue.h"
#include "Sound/SoundNodeAttenuation.h"
#include "Sound/SoundNodeMixer.h"
#include "Sound/SoundNodeWaveParam.h"
#include "Sound/SoundNodeWavePlayer.h"
#include "Sound/SoundWave.h"

#include <limits>

BEGIN_DEFINE_SPEC(
	FAudioAssetEditorSubsystemAttenuationSpec,
	TEXT("Audio.Editor.AudioAssetEditorSubsystem.Attenuation"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	static constexpr const TCHAR* AssetFolder = TEXT("/Game/AudioAssetEditorSubsystemAttenuationSpec");

	UAudioAssetEditorSubsystem* Subsystem = nullptr;
	TArray<TWeakObjectPtr<UObject>> CreatedAssets;

	// A sphere of radius 100 with a 1000 linear falloff: the gain is 0.5 at 600 from its center.
	static FSoundAttenuationSettings MakeLinearSphere(float Radius = 100.0f, float FalloffDistance = 1000.0f)
	{
		FSoundAttenuationSettings Settings;
		Settings.bAttenuate = true;
		Settings.AttenuationShape = EAttenuationShape::Sphere;
		Settings.AttenuationShapeExtents = FVector(Radius, 0.0, 0.0);
		Settings.FalloffDistance = FalloffDistance;
		Settings.DistanceAlgorithm = EAttenuationDistanceModel::Linear;
		return Settings;
	}

	USoundWave* NewWave(const FSoundAttenuationSettings* Settings)
	{
		USoundWave* Wave = NewObject<USoundWave>();
		if (Settings)
		{
			Wave->AttenuationSettings = NewObject<USoundAttenuation>();
			Wave->AttenuationSettings->Attenuation = *Settings;
		}
		return Wave;
	}

	static USoundNodeAttenuation* NewAttenuationNode(USoundCue* SoundCue, const FSoundAttenuationSettings& Settings, USoundNode* ChildNode = nullptr)
	{
		USoundNodeAttenuation* AttenuationNode = NewObject<USoundNodeAttenuation>(SoundCue);
		AttenuationNode->bOverrideAttenuation = true;
		AttenuationNode->AttenuationOverrides = Settings;
		if (ChildNode)
		{
			AttenuationNode->ChildNodes.Add(ChildNode);
		}
		return AttenuationNode;
	}

	static USoundNodeWavePlayer* NewWavePlayer(USoundCue* SoundCue)
	{
		return NewObject<USoundNodeWavePlayer>(SoundCue);
	}

	// A cue that mixes one Attenuation node per entry, each overriding with those settings.
	USoundCue* NewCueWithAttenuationNodes(const TArray<FSoundAttenuationSettings>& NodeSettings)
	{
		USoundCue* SoundCue = NewObject<USoundCue>();
		USoundNodeMixer* Mixer = NewObject<USoundNodeMixer>(SoundCue);
		for (const FSoundAttenuationSettings& Settings : NodeSettings)
		{
			Mixer->ChildNodes.Add(NewAttenuationNode(SoundCue, Settings, NewWavePlayer(SoundCue)));
		}
		SoundCue->FirstNode = Mixer;
		return SoundCue;
	}

	USoundCue* NewCueAsset()
	{
		const FString Name = FString::Printf(TEXT("SC_Spec_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		USoundCue* SoundCue = Cast<USoundCue>(AssetTools.CreateAsset(Name, AssetFolder, USoundCue::StaticClass(), NewObject<USoundCueFactoryNew>()));
		CreatedAssets.Add(SoundCue);
		return SoundCue;
	}

	static FTransform At(double X)
	{
		return FTransform(FVector(X, 0.0, 0.0));
	}

	static FVector ListenerAt(double X, double Y = 0.0)
	{
		return FVector(X, Y, 0.0);
	}

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
	FString CaptureErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	float CallWithoutRaise(TFunction<float()>&& Call)
	{
		float Result = 0.0f;
		const FString Raised = CaptureErrors([&Result, &Call]()
		{
			Result = Call();
		});
		TestEqual(TEXT("Raised error"), Raised, FString());
		return Result;
	}

	void ExpectRaise(TFunction<void()>&& Call, const FString& Expected)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		const FString Raised = CaptureErrors(MoveTemp(Call));
		TestTrue(FString::Printf(TEXT("Raised the expected script error (got '%s')"), *Raised), Raised.Contains(Expected));
	}

	// Hides AssetFolder the way UEFN hides content a creator can't read, until the returned owner is unregistered.
	FName DenyAssetFolder()
	{
		const FName Owner(TEXT("AudioAssetEditorSubsystemAttenuationSpec"));
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		AssetTools.GetFolderPermissionList()->AddDenyListItem(Owner, AssetFolder);
		return Owner;
	}

	static void AllowAssetFolder(FName Owner)
	{
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		AssetTools.GetFolderPermissionList()->UnregisterOwner(Owner);
	}

END_DEFINE_SPEC(FAudioAssetEditorSubsystemAttenuationSpec)

void FAudioAssetEditorSubsystemAttenuationSpec::Define()
{
	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAudioAssetEditorSubsystem>() : nullptr;
		TestNotNull(TEXT("Subsystem"), Subsystem);
	});

	AfterEach([this]()
	{
		TArray<UObject*> ToDelete;
		for (const TWeakObjectPtr<UObject>& Asset : CreatedAssets)
		{
			if (Asset.IsValid())
			{
				ToDelete.Add(Asset.Get());
			}
		}
		ObjectTools::ForceDeleteObjects(ToDelete, false /* bShowConfirmation */);
		CreatedAssets.Reset();
	});

	Describe(TEXT("GetAttenuationGainAtLocation"), [this]()
	{
		It(TEXT("follows the falloff measured from the edge of the shape"), [this]()
		{
			const FSoundAttenuationSettings Settings = MakeLinearSphere();
			TestEqual(TEXT("Inside the sphere"), CallWithoutRaise([this, &Settings]() { return Subsystem->GetAttenuationGainAtLocation(Settings, At(0.0), ListenerAt(50.0)); }), 1.0f);
			TestEqual(TEXT("Halfway through the falloff"), CallWithoutRaise([this, &Settings]() { return Subsystem->GetAttenuationGainAtLocation(Settings, At(0.0), ListenerAt(600.0)); }), 0.5f);
			TestEqual(TEXT("Past the falloff"), CallWithoutRaise([this, &Settings]() { return Subsystem->GetAttenuationGainAtLocation(Settings, At(0.0), ListenerAt(2000.0)); }), 0.0f);
		});

		It(TEXT("measures from the source location"), [this]()
		{
			const FSoundAttenuationSettings Settings = MakeLinearSphere();
			TestEqual(TEXT("Gain"), CallWithoutRaise([this, &Settings]() { return Subsystem->GetAttenuationGainAtLocation(Settings, At(1000.0), ListenerAt(1600.0)); }), 0.5f);
		});

		It(TEXT("orients a box by the source rotation"), [this]()
		{
			FSoundAttenuationSettings Settings = MakeLinearSphere();
			Settings.AttenuationShape = EAttenuationShape::Box;
			Settings.AttenuationShapeExtents = FVector(1000.0, 100.0, 100.0);
			Settings.FalloffDistance = 100.0f;
			const FVector Listener = ListenerAt(0.0, 500.0);
			const FTransform Rotated(FRotator(0.0, 90.0, 0.0));

			TestEqual(TEXT("Beside the box"), CallWithoutRaise([this, &Settings, &Listener]() { return Subsystem->GetAttenuationGainAtLocation(Settings, FTransform::Identity, Listener); }), 0.0f);
			TestEqual(TEXT("Inside the rotated box"), CallWithoutRaise([this, &Settings, &Listener, &Rotated]() { return Subsystem->GetAttenuationGainAtLocation(Settings, Rotated, Listener); }), 1.0f);
		});

		It(TEXT("is 1 when the settings do not attenuate"), [this]()
		{
			FSoundAttenuationSettings Settings = MakeLinearSphere();
			Settings.bAttenuate = false;
			TestEqual(TEXT("Gain"), CallWithoutRaise([this, &Settings]() { return Subsystem->GetAttenuationGainAtLocation(Settings, At(0.0), ListenerAt(2000.0)); }), 1.0f);
		});

		It(TEXT("rejects a positive dB at max for the Natural Sound function"), [this]()
		{
			FSoundAttenuationSettings Settings = MakeLinearSphere();
			Settings.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
			Settings.dBAttenuationAtMax = 6.0f;
			ExpectRaise([this, &Settings]() { Subsystem->GetAttenuationGainAtLocation(Settings, At(0.0), ListenerAt(600.0)); },
				TEXT("GetAttenuationGainAtLocation: dBAttenuationAtMax is 6; the Natural Sound attenuation function needs 0 or less"));
		});

		It(TEXT("rejects a NaN dB at max for the Natural Sound function"), [this]()
		{
			FSoundAttenuationSettings Settings = MakeLinearSphere();
			Settings.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
			Settings.dBAttenuationAtMax = std::numeric_limits<float>::quiet_NaN();
			ExpectRaise([this, &Settings]() { Subsystem->GetAttenuationGainAtLocation(Settings, At(0.0), ListenerAt(600.0)); },
				TEXT("the Natural Sound attenuation function needs 0 or less"));
		});

		It(TEXT("rejects an unknown shape"), [this]()
		{
			FSoundAttenuationSettings Settings = MakeLinearSphere();
			Settings.AttenuationShape = static_cast<EAttenuationShape::Type>(7);
			ExpectRaise([this, &Settings]() { Subsystem->GetAttenuationGainAtLocation(Settings, At(0.0), ListenerAt(600.0)); },
				TEXT("GetAttenuationGainAtLocation: AttenuationShape 7 is not an attenuation shape"));
		});

		It(TEXT("rejects an unknown attenuation function"), [this]()
		{
			FSoundAttenuationSettings Settings = MakeLinearSphere();
			Settings.DistanceAlgorithm = static_cast<EAttenuationDistanceModel>(9);
			ExpectRaise([this, &Settings]() { Subsystem->GetAttenuationGainAtLocation(Settings, At(0.0), ListenerAt(600.0)); },
				TEXT("GetAttenuationGainAtLocation: DistanceAlgorithm 9 is not an attenuation function"));
		});
	});

	Describe(TEXT("GetAttenuationMaxDistance"), [this]()
	{
		It(TEXT("is the shape extent plus the falloff"), [this]()
		{
			const FSoundAttenuationSettings Settings = MakeLinearSphere();
			TestEqual(TEXT("Max distance"), CallWithoutRaise([this, &Settings]() { return Subsystem->GetAttenuationMaxDistance(Settings); }), 1100.0f);
		});

		It(TEXT("is the world maximum when the settings do not attenuate"), [this]()
		{
			FSoundAttenuationSettings Settings = MakeLinearSphere();
			Settings.bAttenuate = false;
			TestEqual(TEXT("Max distance"), CallWithoutRaise([this, &Settings]() { return Subsystem->GetAttenuationMaxDistance(Settings); }), static_cast<float>(FAudioDevice::GetMaxWorldDistance()));
		});

		It(TEXT("is the world maximum when the attenuation never reaches silence"), [this]()
		{
			FSoundAttenuationSettings Settings = MakeLinearSphere();
			Settings.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
			Settings.FalloffMode = ENaturalSoundFalloffMode::Hold;
			TestEqual(TEXT("Max distance"), CallWithoutRaise([this, &Settings]() { return Subsystem->GetAttenuationMaxDistance(Settings); }), static_cast<float>(FAudioDevice::GetMaxWorldDistance()));
		});

		It(TEXT("rejects a positive dB at max for the Natural Sound function"), [this]()
		{
			FSoundAttenuationSettings Settings = MakeLinearSphere();
			Settings.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
			Settings.dBAttenuationAtMax = 6.0f;
			ExpectRaise([this, &Settings]() { Subsystem->GetAttenuationMaxDistance(Settings); },
				TEXT("GetAttenuationMaxDistance: dBAttenuationAtMax is 6"));
		});
	});

	Describe(TEXT("GetSoundAttenuationGainAtLocation"), [this]()
	{
		It(TEXT("uses the attenuation asset of the sound"), [this]()
		{
			const FSoundAttenuationSettings Settings = MakeLinearSphere();
			USoundWave* Wave = NewWave(&Settings);
			TestEqual(TEXT("Gain"), CallWithoutRaise([this, Wave]() { return Subsystem->GetSoundAttenuationGainAtLocation(Wave, At(0.0), ListenerAt(600.0)); }), 0.5f);
		});

		It(TEXT("is 1 for a sound with no attenuation"), [this]()
		{
			USoundWave* Wave = NewWave(nullptr);
			TestEqual(TEXT("Gain"), CallWithoutRaise([this, Wave]() { return Subsystem->GetSoundAttenuationGainAtLocation(Wave, At(0.0), ListenerAt(5000.0)); }), 1.0f);
		});

		It(TEXT("takes the loudest path of a cue"), [this]()
		{
			USoundCue* SoundCue = NewCueWithAttenuationNodes({ MakeLinearSphere(100.0f, 1000.0f), MakeLinearSphere(100.0f, 3000.0f) });
			TestEqual(TEXT("Gain"), CallWithoutRaise([this, SoundCue]() { return Subsystem->GetSoundAttenuationGainAtLocation(SoundCue, At(0.0), ListenerAt(600.0)); }), 1.0f - 500.0f / 3000.0f);
		});

		It(TEXT("is 1 for a cue whose Attenuation node does not attenuate"), [this]()
		{
			FSoundAttenuationSettings Off = MakeLinearSphere();
			Off.bAttenuate = false;
			USoundCue* SoundCue = NewCueWithAttenuationNodes({ MakeLinearSphere(), Off });
			TestEqual(TEXT("Gain"), CallWithoutRaise([this, SoundCue]() { return Subsystem->GetSoundAttenuationGainAtLocation(SoundCue, At(0.0), ListenerAt(2000.0)); }), 1.0f);
		});

		It(TEXT("keeps full gain on a path that passes no Attenuation node"), [this]()
		{
			USoundCue* SoundCue = NewObject<USoundCue>();
			USoundNodeMixer* Mixer = NewObject<USoundNodeMixer>(SoundCue);
			Mixer->ChildNodes.Add(NewAttenuationNode(SoundCue, MakeLinearSphere(), NewWavePlayer(SoundCue)));
			Mixer->ChildNodes.Add(NewWavePlayer(SoundCue));
			SoundCue->FirstNode = Mixer;
			TestEqual(TEXT("Gain"), CallWithoutRaise([this, SoundCue]() { return Subsystem->GetSoundAttenuationGainAtLocation(SoundCue, At(0.0), ListenerAt(2000.0)); }), 1.0f);
		});

		It(TEXT("ignores branches that reach no wave player"), [this]()
		{
			USoundCue* SoundCue = NewObject<USoundCue>();
			USoundNodeMixer* Mixer = NewObject<USoundNodeMixer>(SoundCue);
			Mixer->ChildNodes.Add(NewAttenuationNode(SoundCue, MakeLinearSphere(), NewWavePlayer(SoundCue)));
			Mixer->ChildNodes.Add(NewObject<USoundNodeMixer>(SoundCue));
			Mixer->ChildNodes.Add(NewAttenuationNode(SoundCue, MakeLinearSphere(100.0f, 3000.0f)));
			SoundCue->FirstNode = Mixer;
			TestEqual(TEXT("Gain"), CallWithoutRaise([this, SoundCue]() { return Subsystem->GetSoundAttenuationGainAtLocation(SoundCue, At(0.0), ListenerAt(600.0)); }), 0.5f);
		});

		It(TEXT("counts a Wave Param with nothing connected as a source"), [this]()
		{
			USoundCue* SoundCue = NewObject<USoundCue>();
			SoundCue->FirstNode = NewAttenuationNode(SoundCue, MakeLinearSphere(), NewObject<USoundNodeWaveParam>(SoundCue));
			TestEqual(TEXT("Gain"), CallWithoutRaise([this, SoundCue]() { return Subsystem->GetSoundAttenuationGainAtLocation(SoundCue, At(0.0), ListenerAt(600.0)); }), 0.5f);
		});

		It(TEXT("multiplies nested Attenuation nodes"), [this]()
		{
			USoundCue* SoundCue = NewObject<USoundCue>();
			SoundCue->FirstNode = NewAttenuationNode(SoundCue, MakeLinearSphere(100.0f, 1000.0f),
				NewAttenuationNode(SoundCue, MakeLinearSphere(100.0f, 3000.0f), NewWavePlayer(SoundCue)));
			TestEqual(TEXT("Gain"), CallWithoutRaise([this, SoundCue]() { return Subsystem->GetSoundAttenuationGainAtLocation(SoundCue, At(0.0), ListenerAt(600.0)); }), 0.5f * (1.0f - 500.0f / 3000.0f));
		});

		It(TEXT("multiplies the attenuation of the cue into each path"), [this]()
		{
			USoundCue* SoundCue = NewObject<USoundCue>();
			SoundCue->bOverrideAttenuation = true;
			SoundCue->AttenuationOverrides = MakeLinearSphere(100.0f, 1000.0f);
			USoundNodeMixer* Mixer = NewObject<USoundNodeMixer>(SoundCue);
			Mixer->ChildNodes.Add(NewAttenuationNode(SoundCue, MakeLinearSphere(100.0f, 3000.0f), NewWavePlayer(SoundCue)));
			SoundCue->FirstNode = Mixer;
			TestEqual(TEXT("Through the node"), CallWithoutRaise([this, SoundCue]() { return Subsystem->GetSoundAttenuationGainAtLocation(SoundCue, At(0.0), ListenerAt(600.0)); }), 0.5f * (1.0f - 500.0f / 3000.0f));

			Mixer->ChildNodes.Add(NewWavePlayer(SoundCue));
			TestEqual(TEXT("With a path that passes no node"), CallWithoutRaise([this, SoundCue]() { return Subsystem->GetSoundAttenuationGainAtLocation(SoundCue, At(0.0), ListenerAt(600.0)); }), 0.5f);
		});

		It(TEXT("rejects a cue node whose attenuation cannot be evaluated"), [this]()
		{
			FSoundAttenuationSettings Invalid = MakeLinearSphere();
			Invalid.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
			Invalid.dBAttenuationAtMax = 6.0f;
			USoundCue* SoundCue = NewCueWithAttenuationNodes({ MakeLinearSphere(), Invalid });
			ExpectRaise([this, SoundCue]() { Subsystem->GetSoundAttenuationGainAtLocation(SoundCue, At(0.0), ListenerAt(600.0)); },
				TEXT("GetSoundAttenuationGainAtLocation: dBAttenuationAtMax is 6"));
		});

		It(TEXT("rejects a cue whose own attenuation cannot be evaluated"), [this]()
		{
			USoundCue* SoundCue = NewCueWithAttenuationNodes({ MakeLinearSphere() });
			SoundCue->bOverrideAttenuation = true;
			SoundCue->AttenuationOverrides = MakeLinearSphere();
			SoundCue->AttenuationOverrides.AttenuationShape = static_cast<EAttenuationShape::Type>(7);
			ExpectRaise([this, SoundCue]() { Subsystem->GetSoundAttenuationGainAtLocation(SoundCue, At(0.0), ListenerAt(600.0)); },
				TEXT("GetSoundAttenuationGainAtLocation: AttenuationShape 7 is not an attenuation shape"));
		});

		It(TEXT("rejects a null sound"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetSoundAttenuationGainAtLocation(nullptr, At(0.0), ListenerAt(600.0)); },
				TEXT("GetSoundAttenuationGainAtLocation: Sound must not be None"));
		});

		It(TEXT("rejects a sound the user cannot see"), [this]()
		{
			USoundCue* SoundCue = NewCueAsset();
			const FName Owner = DenyAssetFolder();
			ON_SCOPE_EXIT
			{
				AllowAssetFolder(Owner);
			};

			ExpectRaise([this, SoundCue]() { Subsystem->GetSoundAttenuationGainAtLocation(SoundCue, At(0.0), ListenerAt(600.0)); },
				TEXT("is not accessible"));
		});
	});

	Describe(TEXT("GetSoundMaxDistance"), [this]()
	{
		It(TEXT("follows edits to the attenuation asset"), [this]()
		{
			const FSoundAttenuationSettings Settings = MakeLinearSphere();
			USoundWave* Wave = NewWave(&Settings);
			TestEqual(TEXT("Max distance"), CallWithoutRaise([this, Wave]() { return Subsystem->GetSoundMaxDistance(Wave); }), 1100.0f);

			Wave->AttenuationSettings->Attenuation.FalloffDistance = 5000.0f;
			TestEqual(TEXT("Max distance after the edit"), CallWithoutRaise([this, Wave]() { return Subsystem->GetSoundMaxDistance(Wave); }), 5100.0f);
		});

		It(TEXT("is the world maximum for a sound with no attenuation"), [this]()
		{
			USoundWave* Wave = NewWave(nullptr);
			TestEqual(TEXT("Max distance"), CallWithoutRaise([this, Wave]() { return Subsystem->GetSoundMaxDistance(Wave); }), static_cast<float>(FAudioDevice::GetMaxWorldDistance()));
		});

		It(TEXT("takes the farthest Attenuation node of a cue"), [this]()
		{
			USoundCue* SoundCue = NewCueWithAttenuationNodes({ MakeLinearSphere(100.0f, 1000.0f), MakeLinearSphere(100.0f, 3000.0f) });
			TestEqual(TEXT("Max distance"), CallWithoutRaise([this, SoundCue]() { return Subsystem->GetSoundMaxDistance(SoundCue); }), 3100.0f);
		});

		It(TEXT("rejects a cue node whose attenuation cannot be evaluated"), [this]()
		{
			FSoundAttenuationSettings Invalid = MakeLinearSphere();
			Invalid.AttenuationShape = static_cast<EAttenuationShape::Type>(7);
			USoundCue* SoundCue = NewCueWithAttenuationNodes({ Invalid });
			ExpectRaise([this, SoundCue]() { Subsystem->GetSoundMaxDistance(SoundCue); },
				TEXT("GetSoundMaxDistance: AttenuationShape 7 is not an attenuation shape"));
		});

		It(TEXT("rejects a cue whose own attenuation cannot be evaluated"), [this]()
		{
			USoundCue* SoundCue = NewCueWithAttenuationNodes({ MakeLinearSphere() });
			SoundCue->bOverrideAttenuation = true;
			SoundCue->AttenuationOverrides = MakeLinearSphere();
			SoundCue->AttenuationOverrides.AttenuationShape = static_cast<EAttenuationShape::Type>(7);
			ExpectRaise([this, SoundCue]() { Subsystem->GetSoundMaxDistance(SoundCue); },
				TEXT("GetSoundMaxDistance: AttenuationShape 7 is not an attenuation shape"));
		});

		It(TEXT("rejects a null sound"), [this]()
		{
			ExpectRaise([this]() { Subsystem->GetSoundMaxDistance(nullptr); }, TEXT("GetSoundMaxDistance: Sound must not be None"));
		});

		It(TEXT("rejects a sound the user cannot see"), [this]()
		{
			USoundCue* SoundCue = NewCueAsset();
			const FName Owner = DenyAssetFolder();
			ON_SCOPE_EXIT
			{
				AllowAssetFolder(Owner);
			};

			ExpectRaise([this, SoundCue]() { Subsystem->GetSoundMaxDistance(SoundCue); }, TEXT("is not accessible"));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
