// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DSP/Dsp.h"
#include "Editor.h"
#include "Meter.h"
#include "MeterAnalyzer.h"
#include "MeterFactory.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/PropertyAccessUtil.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

BEGIN_DEFINE_SPEC(
	FMeterSettingsSpec,
	TEXT("Audio.Synesthesia.MeterSettings"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	static constexpr int32 SampleRate = 48000;
	static constexpr int32 DefaultAttackMs = 300;
	static constexpr int32 DefaultReleaseMs = 300;
	static constexpr int32 DefaultPeakHoldMs = 100;

	TStrongObjectPtr<UMeterSettings> Settings;

	// Sets a property the way the details panel and Python's set_editor_property do, with change notifications.
	template<typename ValueType>
	static bool SetThroughEditPath(UMeterSettings& InSettings, const FName PropertyName, const ValueType& Value)
	{
		const FProperty* Property = FindFProperty<FProperty>(UMeterSettings::StaticClass(), PropertyName);
		if (!Property)
		{
			return false;
		}
		const EPropertyAccessResultFlags Result = PropertyAccessUtil::SetPropertyValue_Object(
			Property, &InSettings, Property, &Value, INDEX_NONE, PropertyAccessUtil::EditorReadOnlyFlags, EPropertyAccessChangeNotifyMode::Default);
		return Result == EPropertyAccessResultFlags::Success;
	}

	static float MeasureFullScaleSineDb(const UMeterSettings& InSettings);

END_DEFINE_SPEC(FMeterSettingsSpec)

float FMeterSettingsSpec::MeasureFullScaleSineDb(const UMeterSettings& InSettings)
{
	const TUniquePtr<Audio::IAnalyzerSettings> AnalyzerSettings = InSettings.GetSettings(SampleRate, 1);
	Audio::FMeterAnalyzer Analyzer(SampleRate, 1, *static_cast<const Audio::FMeterSettings*>(AnalyzerSettings.Get()));

	// One second of a 997 Hz sine (not a divisor of the sample rate, so the samples sweep the waveform) in the realtime
	// meter's 10 ms blocks. The last block reads long after any attack has settled.
	constexpr int32 BlockFrames = SampleRate / 100;
	constexpr int32 NumBlocks = 100;
	constexpr double Frequency = 997.0;
	TArray<float> Block;
	Block.SetNumUninitialized(BlockFrames);
	Audio::FMeterAnalyzerResults Results;
	for (int32 BlockIndex = 0; BlockIndex < NumBlocks; ++BlockIndex)
	{
		for (int32 FrameIndex = 0; FrameIndex < BlockFrames; ++FrameIndex)
		{
			const double Time = static_cast<double>(BlockIndex * BlockFrames + FrameIndex) / SampleRate;
			Block[FrameIndex] = static_cast<float>(FMath::Sin(UE_DOUBLE_TWO_PI * Frequency * Time));
		}
		Results = Analyzer.ProcessAudio(Block);
	}
	return Audio::ConvertToDecibels(Results.MeterValues[0]);
}

void FMeterSettingsSpec::Define()
{
	BeforeEach([this]()
	{
		Settings = TStrongObjectPtr<UMeterSettings>(NewObject<UMeterSettings>(GetTransientPackage(), NAME_None, RF_Transactional));
	});

	AfterEach([this]()
	{
		Settings.Reset();
	});

	It("sets zero attack and digital response when PeakMode is set to Peak through the edit path", [this]()
	{
		TestTrue(TEXT("Set PeakMode"), SetThroughEditPath(*Settings, GET_MEMBER_NAME_CHECKED(UMeterSettings, PeakMode), EMeterPeakType::Peak));

		TestEqual(TEXT("PeakMode"), Settings->PeakMode, EMeterPeakType::Peak);
		TestEqual(TEXT("MeterAttackTime"), Settings->MeterAttackTime, 0);
		TestFalse(TEXT("bIsAnalog"), Settings->bIsAnalog);
		TestEqual(TEXT("MeterReleaseTime stays"), Settings->MeterReleaseTime, DefaultReleaseMs);
		TestEqual(TEXT("PeakHoldTime stays"), Settings->PeakHoldTime, DefaultPeakHoldMs);
	});

	It("sets zero attack and digital response when PeakMode is set to TruePeak through the edit path", [this]()
	{
		TestTrue(TEXT("Set PeakMode"), SetThroughEditPath(*Settings, GET_MEMBER_NAME_CHECKED(UMeterSettings, PeakMode), EMeterPeakType::TruePeak));

		TestEqual(TEXT("MeterAttackTime"), Settings->MeterAttackTime, 0);
		TestFalse(TEXT("bIsAnalog"), Settings->bIsAnalog);
		TestEqual(TEXT("MeterReleaseTime stays"), Settings->MeterReleaseTime, DefaultReleaseMs);
	});

	It("keeps the attack and response when PeakMode is set to RootMeanSquared or MeanSquared", [this]()
	{
		Settings->PeakMode = EMeterPeakType::Peak;
		Settings->MeterAttackTime = 50;

		TestTrue(TEXT("Set RootMeanSquared"), SetThroughEditPath(*Settings, GET_MEMBER_NAME_CHECKED(UMeterSettings, PeakMode), EMeterPeakType::RootMeanSquared));
		TestEqual(TEXT("MeterAttackTime after RootMeanSquared"), Settings->MeterAttackTime, 50);
		TestTrue(TEXT("bIsAnalog after RootMeanSquared"), Settings->bIsAnalog);

		TestTrue(TEXT("Set MeanSquared"), SetThroughEditPath(*Settings, GET_MEMBER_NAME_CHECKED(UMeterSettings, PeakMode), EMeterPeakType::MeanSquared));
		TestEqual(TEXT("MeterAttackTime after MeanSquared"), Settings->MeterAttackTime, 50);
		TestTrue(TEXT("bIsAnalog after MeanSquared"), Settings->bIsAnalog);
	});

	It("keeps an attack set after the switch to Peak when other properties are edited", [this]()
	{
		TestTrue(TEXT("Set PeakMode"), SetThroughEditPath(*Settings, GET_MEMBER_NAME_CHECKED(UMeterSettings, PeakMode), EMeterPeakType::Peak));
		TestTrue(TEXT("Set MeterAttackTime"), SetThroughEditPath(*Settings, GET_MEMBER_NAME_CHECKED(UMeterSettings, MeterAttackTime), 20));
		TestTrue(TEXT("Set MeterReleaseTime"), SetThroughEditPath(*Settings, GET_MEMBER_NAME_CHECKED(UMeterSettings, MeterReleaseTime), 500));
		TestTrue(TEXT("Set bIsAnalog"), SetThroughEditPath(*Settings, GET_MEMBER_NAME_CHECKED(UMeterSettings, bIsAnalog), true));

		TestEqual(TEXT("MeterAttackTime"), Settings->MeterAttackTime, 20);
		TestEqual(TEXT("MeterReleaseTime"), Settings->MeterReleaseTime, 500);
		TestTrue(TEXT("bIsAnalog"), Settings->bIsAnalog);
	});

	It("leaves the attack alone when PeakMode is assigned without the edit path", [this]()
	{
		Settings->PeakMode = EMeterPeakType::Peak;

		TestEqual(TEXT("MeterAttackTime"), Settings->MeterAttackTime, DefaultAttackMs);
		TestTrue(TEXT("bIsAnalog"), Settings->bIsAnalog);
	});

	It("reads a full-scale sine at 0 dB in Peak mode after the switch, and more than 3 dB low with the default attack", [this]()
	{
		Settings->PeakMode = EMeterPeakType::Peak;
		const float SmoothedDb = MeasureFullScaleSineDb(*Settings);
		TestTrue(FString::Printf(TEXT("With the 300 ms analog attack, Peak mode reads %.2f dB, more than 3 dB under the peak"), SmoothedDb), SmoothedDb < -3.f);

		Settings->PeakMode = EMeterPeakType::RootMeanSquared;
		TestTrue(TEXT("Set PeakMode"), SetThroughEditPath(*Settings, GET_MEMBER_NAME_CHECKED(UMeterSettings, PeakMode), EMeterPeakType::Peak));
		TestNearlyEqual(TEXT("Peak mode after the switch, dB"), MeasureFullScaleSineDb(*Settings), 0.f, 0.05f);
	});

	It("reads a full-scale sine at 0 dB in TruePeak mode after the switch", [this]()
	{
		TestTrue(TEXT("Set PeakMode"), SetThroughEditPath(*Settings, GET_MEMBER_NAME_CHECKED(UMeterSettings, PeakMode), EMeterPeakType::TruePeak));
		TestNearlyEqual(TEXT("TruePeak mode after the switch, dB"), MeasureFullScaleSineDb(*Settings), 0.f, 0.1f);
	});

	It("undoes the attack and response change with the PeakMode change", [this]()
	{
		if (!TestNotNull(TEXT("GEditor"), GEditor))
		{
			return;
		}

		{
			FScopedTransaction Transaction(NSLOCTEXT("MeterSettingsTest", "SetPeakMode", "Set PeakMode"));
			TestTrue(TEXT("Set PeakMode"), SetThroughEditPath(*Settings, GET_MEMBER_NAME_CHECKED(UMeterSettings, PeakMode), EMeterPeakType::Peak));
		}
		TestEqual(TEXT("MeterAttackTime before undo"), Settings->MeterAttackTime, 0);

		TestTrue(TEXT("UndoTransaction"), GEditor->UndoTransaction());

		TestEqual(TEXT("PeakMode after undo"), Settings->PeakMode, EMeterPeakType::RootMeanSquared);
		TestEqual(TEXT("MeterAttackTime after undo"), Settings->MeterAttackTime, DefaultAttackMs);
		TestTrue(TEXT("bIsAnalog after undo"), Settings->bIsAnalog);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
