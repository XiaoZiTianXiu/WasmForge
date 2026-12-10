// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Curves/RichCurve.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundConcurrency.h"
#include "Templates/Function.h"
#include "UObject/Class.h"

namespace SoundSettingsEqualityTest
{
	// The comparison Python's == uses on structs that opt into value equality.
	template<typename SettingsType>
	bool CompareAsScript(const SettingsType& A, const SettingsType& B)
	{
		return SettingsType::StaticStruct()->CompareScriptStruct(&A, &B, PPF_None);
	}

	template<typename SettingsType>
	void TestEqualityBasics(FAutomationTestBase& Test, const SettingsType& Changed)
	{
		Test.TestTrue(TEXT("Opts into value equality"), (SettingsType::StaticStruct()->StructFlags & STRUCT_IdenticalNative) != 0);

		const SettingsType DefaultA;
		const SettingsType DefaultB;
		Test.TestTrue(TEXT("Default equals default"), CompareAsScript(DefaultA, DefaultB));
		Test.TestTrue(TEXT("Default equals default (operator==)"), DefaultA == DefaultB);

		const SettingsType Copy = Changed;
		Test.TestTrue(TEXT("Changed settings equal their copy"), CompareAsScript(Changed, Copy));
		Test.TestTrue(TEXT("Changed settings equal their copy (operator==)"), Changed == Copy);
		Test.TestFalse(TEXT("Changed settings differ from default"), CompareAsScript(Changed, DefaultA));
	}

	template<typename SettingsType>
	void TestChangeIsUnequal(FAutomationTestBase& Test, const TCHAR* Field, TFunctionRef<void(SettingsType&)> Change)
	{
		const SettingsType Original;
		SettingsType Modified;
		Change(Modified);
		Test.TestFalse(*FString::Printf(TEXT("Changing %s makes the settings unequal"), Field), CompareAsScript(Original, Modified));
		Test.TestFalse(*FString::Printf(TEXT("Changing %s makes the settings unequal (operator==)"), Field), Original == Modified);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoundAttenuationSettingsEqualityTest,
	"Audio.Engine.SoundAttenuationSettings.Equality",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSoundAttenuationSettingsEqualityTest::RunTest(const FString& Parameters)
{
	using namespace SoundSettingsEqualityTest;
	using FSettings = FSoundAttenuationSettings;

	FSettings Changed;
	Changed.FalloffDistance += 100.0f;
	Changed.CustomAttenuationCurve.GetRichCurve()->AddKey(0.0f, 1.0f);
	Changed.SubmixSendSettings.AddDefaulted();
	TestEqualityBasics(*this, Changed);

	// Fields that are easy to miss in a hand-written comparison.
	TestChangeIsUnequal<FSettings>(*this, TEXT("ConeOffset"), [](FSettings& S) { S.ConeOffset += 1.0f; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("ConeSphereRadius"), [](FSettings& S) { S.ConeSphereRadius += 1.0f; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("ConeSphereFalloffDistance"), [](FSettings& S) { S.ConeSphereFalloffDistance += 1.0f; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("CustomAttenuationCurve"), [](FSettings& S) { S.CustomAttenuationCurve.GetRichCurve()->AddKey(0.0f, 1.0f); });
	TestChangeIsUnequal<FSettings>(*this, TEXT("bEnableFocusInterpolation"), [](FSettings& S) { S.bEnableFocusInterpolation = !S.bEnableFocusInterpolation; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("bEnableOcclusion"), [](FSettings& S) { S.bEnableOcclusion = !S.bEnableOcclusion; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("bUseComplexCollisionForOcclusion"), [](FSettings& S) { S.bUseComplexCollisionForOcclusion = !S.bUseComplexCollisionForOcclusion; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("bEnablePriorityAttenuation"), [](FSettings& S) { S.bEnablePriorityAttenuation = !S.bEnablePriorityAttenuation; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("bEnableSourceDataOverride"), [](FSettings& S) { S.bEnableSourceDataOverride = !S.bEnableSourceDataOverride; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("BinauralRadius"), [](FSettings& S) { S.BinauralRadius += 1.0f; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("CustomLowpassAirAbsorptionCurve"), [](FSettings& S) { S.CustomLowpassAirAbsorptionCurve.GetRichCurve()->AddKey(0.0f, 1.0f); });
	TestChangeIsUnequal<FSettings>(*this, TEXT("CustomHighpassAirAbsorptionCurve"), [](FSettings& S) { S.CustomHighpassAirAbsorptionCurve.GetRichCurve()->AddKey(0.0f, 1.0f); });
	TestChangeIsUnequal<FSettings>(*this, TEXT("AbsorptionMethod"), [](FSettings& S) { S.AbsorptionMethod = S.AbsorptionMethod == EAirAbsorptionMethod::Linear ? EAirAbsorptionMethod::CustomCurve : EAirAbsorptionMethod::Linear; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("ReverbSendMethod"), [](FSettings& S) { S.ReverbSendMethod = S.ReverbSendMethod == EReverbSendMethod::Linear ? EReverbSendMethod::CustomCurve : EReverbSendMethod::Linear; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("PriorityAttenuationMethod"), [](FSettings& S) { S.PriorityAttenuationMethod = S.PriorityAttenuationMethod == EPriorityAttenuationMethod::Linear ? EPriorityAttenuationMethod::CustomCurve : EPriorityAttenuationMethod::Linear; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("NonFocusDistanceScale"), [](FSettings& S) { S.NonFocusDistanceScale += 1.0f; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("FocusAttackInterpSpeed"), [](FSettings& S) { S.FocusAttackInterpSpeed += 1.0f; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("FocusReleaseInterpSpeed"), [](FSettings& S) { S.FocusReleaseInterpSpeed += 1.0f; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("ManualReverbSendLevel"), [](FSettings& S) { S.ManualReverbSendLevel += 0.1f; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("PriorityAttenuationMin"), [](FSettings& S) { S.PriorityAttenuationMin += 0.1f; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("PriorityAttenuationMax"), [](FSettings& S) { S.PriorityAttenuationMax += 0.1f; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("PriorityAttenuationDistanceMin"), [](FSettings& S) { S.PriorityAttenuationDistanceMin += 1.0f; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("PriorityAttenuationDistanceMax"), [](FSettings& S) { S.PriorityAttenuationDistanceMax += 1.0f; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("ManualPriorityAttenuation"), [](FSettings& S) { S.ManualPriorityAttenuation += 0.1f; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("CustomReverbSendCurve"), [](FSettings& S) { S.CustomReverbSendCurve.GetRichCurve()->AddKey(0.0f, 1.0f); });
	TestChangeIsUnequal<FSettings>(*this, TEXT("SubmixSendSettings"), [](FSettings& S) { S.SubmixSendSettings.AddDefaulted(); });
	TestChangeIsUnequal<FSettings>(*this, TEXT("SubmixSendSettings element"), [](FSettings& S) { S.SubmixSendSettings.AddDefaulted(); S.SubmixSendSettings[0].MaxSendLevel = 0.5f; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("CustomPriorityAttenuationCurve"), [](FSettings& S) { S.CustomPriorityAttenuationCurve.GetRichCurve()->AddKey(0.0f, 1.0f); });

	// A changed curve key value, not just a key count.
	{
		FSettings A;
		FSettings B;
		A.CustomAttenuationCurve.GetRichCurve()->AddKey(0.0f, 1.0f);
		B.CustomAttenuationCurve.GetRichCurve()->AddKey(0.0f, 0.5f);
		TestFalse(TEXT("Curves with different key values are unequal"), CompareAsScript(A, B));
	}

#if WITH_EDITORONLY_DATA
	// Deprecated fields are only read when loading old data, so they don't count.
	{
		FSettings A;
		FSettings B;
		B.OmniRadius_DEPRECATED += 1.0f;
		TestTrue(TEXT("A deprecated field doesn't affect equality"), CompareAsScript(A, B));
		TestTrue(TEXT("A deprecated field doesn't affect equality (operator==)"), A == B);
	}
#endif

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoundConcurrencySettingsEqualityTest,
	"Audio.Engine.SoundConcurrencySettings.Equality",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSoundConcurrencySettingsEqualityTest::RunTest(const FString& Parameters)
{
	using namespace SoundSettingsEqualityTest;
	using FSettings = FSoundConcurrencySettings;

	FSettings Changed;
	Changed.RetriggerTime += 1.0f;
	TestEqualityBasics(*this, Changed);

	TestChangeIsUnequal<FSettings>(*this, TEXT("MaxCount"), [](FSettings& S) { S.MaxCount += 1; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("bLimitToOwner"), [](FSettings& S) { S.bLimitToOwner = !S.bLimitToOwner; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("ResolutionRule"), [](FSettings& S) { S.ResolutionRule = S.ResolutionRule == EMaxConcurrentResolutionRule::StopOldest ? EMaxConcurrentResolutionRule::StopQuietest : EMaxConcurrentResolutionRule::StopOldest; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("VolumeScaleMode"), [](FSettings& S) { S.VolumeScaleMode = S.VolumeScaleMode == EConcurrencyVolumeScaleMode::Default ? EConcurrencyVolumeScaleMode::Distance : EConcurrencyVolumeScaleMode::Default; });
	TestChangeIsUnequal<FSettings>(*this, TEXT("VoiceStealReleaseTime"), [](FSettings& S) { S.VoiceStealReleaseTime += 1.0f; });

#if WITH_EDITOR
	// PlatformMaxCount is a nested per-platform struct.
	{
		FSettings A;
		FSettings B;
		A.SetEnableMaxCountPlatformScaling(true);
		B.SetEnableMaxCountPlatformScaling(true);
		TestTrue(TEXT("Same platform scaling compares equal"), CompareAsScript(A, B));
		B.SetPlatformMaxCount(FPerPlatformInt(7));
		TestFalse(TEXT("A changed PlatformMaxCount makes the settings unequal"), CompareAsScript(A, B));
		TestFalse(TEXT("A changed PlatformMaxCount makes the settings unequal (operator==)"), A == B);
	}
#endif

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
