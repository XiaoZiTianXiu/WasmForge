// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

// Fortnite cooks on x64. Arm64 builds encode differently and append "_arm64" to streamed audio keys, so the goldens
// only apply to x64.
#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_CPU_X86_FAMILY

#include "AudioDerivedData.h"
#include "AudioEditorModule.h"
#include "HAL/FileManager.h"
#include "Hash/xxhash.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "Sound/SoundWave.h"
#include "UObject/Package.h"

// Outside the spec so its default member initializer is usable in the spec's static goldens; clang rejects that inside.
namespace SoundWaveCookGuardSpecPrivate
{
	struct FGolden
	{
		const TCHAR* Case;
		const TCHAR* Key;
		const TCHAR* CookedHash;
		// Linux's OGG encoder writes different bytes from Win64 and Mac, but the same ones on every Linux run.
		const TCHAR* LinuxCookedHash = nullptr;
	};
}

// Pins the audio DDC keys and cooked bytes for a fixed set of synthetic waves, so a change that would alter cooked audio
// data or invalidate cached audio fails here instead of showing up as patch delta. If a change here is intended, run a
// BuildDiff job to measure the patch impact and raise it in #dev-install-and-patch-times-ext before updating the goldens.
BEGIN_DEFINE_SPEC(
	FSoundWaveCookGuardSpec,
	TEXT("Audio.Editor.CookGuard"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	static constexpr int32 SampleRate = 48000;
	static constexpr int32 NumFrames = SampleRate;

	using FGolden = SoundWaveCookGuardSpecPrivate::FGolden;

	// Captured from the current code. Regenerate by clearing an entry; the failure prints its replacement. An empty cooked
	// hash checks the key only: Opus output differs between machines.
	static inline const TArray<FGolden> InlineGoldens =
	{
		{ TEXT("1ch_ADPCM"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_ADPCM_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_")
			TEXT("32000.000000_SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_")
			TEXT("INLC_FALSE_LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_0007_QLT_80_CHN_1_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000100000001000000042_")
			TEXT("RAW9130c8926a978fcc6335130355cab7c4fc48210f"),
			TEXT("70ccda3a4753a510") },
		{ TEXT("1ch_BINKA"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_BINKA_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_")
			TEXT("32000.000000_SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_")
			TEXT("INLC_FALSE_LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_000B_QLT_80_CHN_1_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000100000000000000042_")
			TEXT("RAW9130c8926a978fcc6335130355cab7c4fc48210f"),
			TEXT("8869bdc89a17755a") },
		{ TEXT("1ch_PCM"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_PCM_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_32000.000000_")
			TEXT("SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_INLC_FALSE_")
			TEXT("LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_0007_QLT_100_CHN_1_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000100000002000000042_")
			TEXT("RAW9130c8926a978fcc6335130355cab7c4fc48210f"),
			TEXT("1877073f715a761b") },
		{ TEXT("1ch_RADA"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_RADA_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_32000.000000_")
			TEXT("SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_INLC_FALSE_")
			TEXT("LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_0005_QLT_80_CHN_1_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000100000006000000042_")
			TEXT("RAW9130c8926a978fcc6335130355cab7c4fc48210f"),
			TEXT("7de911d792116210") },
		{ TEXT("2ch_ADPCM"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_ADPCM_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_")
			TEXT("32000.000000_SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_")
			TEXT("INLC_FALSE_LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_0007_QLT_80_CHN_2_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000200000001000000042_")
			TEXT("RAW10194965216acdb4ed544952fe92abb406cc85b6"),
			TEXT("728647b5e7f775ce") },
		{ TEXT("2ch_BINKA"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_BINKA_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_")
			TEXT("32000.000000_SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_")
			TEXT("INLC_FALSE_LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_000B_QLT_80_CHN_2_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000200000000000000042_")
			TEXT("RAW10194965216acdb4ed544952fe92abb406cc85b6"),
			TEXT("3b3ae43b8a6fb9e9") },
		{ TEXT("2ch_PCM"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_PCM_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_32000.000000_")
			TEXT("SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_INLC_FALSE_")
			TEXT("LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_0007_QLT_100_CHN_2_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000200000002000000042_")
			TEXT("RAW10194965216acdb4ed544952fe92abb406cc85b6"),
			TEXT("255cb1628d660f7b") },
		{ TEXT("2ch_RADA"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_RADA_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_32000.000000_")
			TEXT("SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_INLC_FALSE_")
			TEXT("LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_0005_QLT_80_CHN_2_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000200000006000000042_")
			TEXT("RAW10194965216acdb4ed544952fe92abb406cc85b6"),
			TEXT("f7bfa3c9498c387c") },
		{ TEXT("6ch_ADPCM"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_ADPCM_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_")
			TEXT("32000.000000_SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_")
			TEXT("INLC_FALSE_LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_0007_QLT_80_CHN_6_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000600000001000000042_")
			TEXT("RAWc16acdd7d6df742790c67193a7236a8a67d20407"),
			TEXT("fcf92d256f34e6bb") },
		{ TEXT("6ch_BINKA"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_BINKA_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_")
			TEXT("32000.000000_SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_")
			TEXT("INLC_FALSE_LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_000B_QLT_80_CHN_6_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000600000000000000042_")
			TEXT("RAWc16acdd7d6df742790c67193a7236a8a67d20407"),
			TEXT("9bbe89cd8e0213c4") },
		{ TEXT("6ch_PCM"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_PCM_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_32000.000000_")
			TEXT("SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_INLC_FALSE_")
			TEXT("LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_0007_QLT_100_CHN_6_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000600000002000000042_")
			TEXT("RAWc16acdd7d6df742790c67193a7236a8a67d20407"),
			TEXT("2ff19693f32a77e3") },
		{ TEXT("6ch_RADA"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_RADA_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_32000.000000_")
			TEXT("SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_INLC_FALSE_")
			TEXT("LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_0005_QLT_80_CHN_6_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000600000006000000042_")
			TEXT("RAWc16acdd7d6df742790c67193a7236a8a67d20407"),
			TEXT("c54e365af24668ae") },
		{ TEXT("1ch_OGG"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_OGG_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_32000.000000_")
			TEXT("SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_INLC_FALSE_")
			TEXT("LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_0006_QLT_80_CHN_1_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000100000005000000042_")
			TEXT("RAW9130c8926a978fcc6335130355cab7c4fc48210f"),
			TEXT("b90b409b97310cd3"), TEXT("3152018bb6667f8e") },
		{ TEXT("1ch_OPUS"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_OPUS_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_32000.000000_")
			TEXT("SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_INLC_FALSE_")
			TEXT("LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_000D_QLT_80_CHN_1_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000100000003000000042_")
			TEXT("RAW9130c8926a978fcc6335130355cab7c4fc48210f"),
			TEXT("") },
		{ TEXT("2ch_OGG"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_OGG_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_32000.000000_")
			TEXT("SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_INLC_FALSE_")
			TEXT("LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_0006_QLT_80_CHN_2_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000200000005000000042_")
			TEXT("RAW10194965216acdb4ed544952fe92abb406cc85b6"),
			TEXT("12be8f5d61f59d94"), TEXT("c7f3ba113f843eab") },
		{ TEXT("2ch_OPUS"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_OPUS_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_32000.000000_")
			TEXT("SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_INLC_FALSE_")
			TEXT("LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_000D_QLT_80_CHN_2_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000200000003000000042_")
			TEXT("RAW10194965216acdb4ed544952fe92abb406cc85b6"),
			TEXT("") },
		{ TEXT("6ch_OGG"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_OGG_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_32000.000000_")
			TEXT("SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_INLC_FALSE_")
			TEXT("LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_0006_QLT_80_CHN_6_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000600000005000000042_")
			TEXT("RAWc16acdd7d6df742790c67193a7236a8a67d20407"),
			TEXT("a75b47ea46b1abbf"), TEXT("dcaa8e7dec448918") },
		{ TEXT("6ch_OPUS"),
			TEXT("Audio_64e45415311549acbee28698853aa3a4_OPUS_SCVER_5028_R4DV_FALSE_SR0_48000.000000_SR1_32000.000000_")
			TEXT("SR2_24000.000000_SR3_12000.000000_SR4_8000.000000_QMOD_1.000000_CQLT_-1_ASTH_0.000000_INLC_FALSE_")
			TEXT("LCK1_0.000000_CSZE_65536_LCF_FALSE_ZCS_256_MCSO_-1_END_000D_QLT_80_CHN_6_SRQ_")
			TEXT("ESoundwaveSampleRateSettings::Max_CK1_0.000000_C00C6A2D0000000600000003000000042_")
			TEXT("RAWc16acdd7d6df742790c67193a7236a8a67d20407"),
			TEXT("") },
	};

	static inline const TArray<FGolden> StreamedGoldens =
	{
		{ TEXT("2ch_ADPCM"),
			TEXT("STREAMEDAUDIO_479371f6537b4fc1be91786813e83a16_ADPCM_SCVER_5028_R4DV_false_SR0_48000$2e000000_SR1_")
			TEXT("32000$2e000000_SR2_24000$2e000000_SR3_12000$2e000000_SR4_8000$2e000000_QMOD_1$2e000000_CQLT_$2d1_")
			TEXT("ASTH_0$2e000000_INLC_false_LCK1_0$2e000000_CSZE_65536_LCF_false_ZCS_256_MCSO_$2d1_END_7_QLT_80_CHN_")
			TEXT("2_SRQ_ESoundwaveSampleRateSettings$3a$3aMax_CK1_0$2e000000__C00C6A2D000000020000000100000003_")
			TEXT("RAW10194965216acdb4ed544952fe92abb406cc85b6"),
			TEXT("-") },
		{ TEXT("2ch_BINKA"),
			TEXT("STREAMEDAUDIO_479371f6537b4fc1be91786813e83a16_BINKA_SCVER_5028_R4DV_false_SR0_48000$2e000000_SR1_")
			TEXT("32000$2e000000_SR2_24000$2e000000_SR3_12000$2e000000_SR4_8000$2e000000_QMOD_1$2e000000_CQLT_$2d1_")
			TEXT("ASTH_0$2e000000_INLC_false_LCK1_0$2e000000_CSZE_65536_LCF_false_ZCS_256_MCSO_$2d1_END_11_QLT_80_CHN_")
			TEXT("2_SRQ_ESoundwaveSampleRateSettings$3a$3aMax_CK1_0$2e000000__C00C6A2D000000020000000000000003_")
			TEXT("RAW10194965216acdb4ed544952fe92abb406cc85b6"),
			TEXT("-") },
		{ TEXT("2ch_RADA"),
			TEXT("STREAMEDAUDIO_479371f6537b4fc1be91786813e83a16_RADA_SCVER_5028_R4DV_false_SR0_48000$2e000000_SR1_")
			TEXT("32000$2e000000_SR2_24000$2e000000_SR3_12000$2e000000_SR4_8000$2e000000_QMOD_1$2e000000_CQLT_$2d1_")
			TEXT("ASTH_0$2e000000_INLC_false_LCK1_0$2e000000_CSZE_65536_LCF_false_ZCS_256_MCSO_$2d1_END_5_QLT_80_CHN_")
			TEXT("2_SRQ_ESoundwaveSampleRateSettings$3a$3aMax_CK1_0$2e000000__C00C6A2D000000020000000600000003_")
			TEXT("RAW10194965216acdb4ed544952fe92abb406cc85b6"),
			TEXT("-") },
	};

	TArray<FString> TempFiles;
	TArray<TWeakObjectPtr<USoundWave>> Created;

	// Integer-only sawtooth, so the source audio is bit-identical on every machine.
	static int16 SampleValue(int32 Channel, int32 Frame)
	{
		const int32 Step = 37 * (Channel + 1);
		return static_cast<int16>((((Frame * Step) & 0xFFFF) - 0x8000) / 4);
	}

	template<typename T>
	static void Append(TArray<uint8>& Out, T Value)
	{
		Out.Append(reinterpret_cast<const uint8*>(&Value), sizeof(T));
	}

	static TArray<uint8> MakeWave(int32 NumChannels)
	{
		const uint32 DataSize = NumFrames * NumChannels * sizeof(int16);
		const uint16 BlockAlign = static_cast<uint16>(NumChannels * sizeof(int16));

		TArray<uint8> Wave;
		Wave.Append(reinterpret_cast<const uint8*>("RIFF"), 4);
		Append<uint32>(Wave, 4 + (8 + 16) + (8 + DataSize));
		Wave.Append(reinterpret_cast<const uint8*>("WAVEfmt "), 8);
		Append<uint32>(Wave, 16);
		Append<uint16>(Wave, 1);
		Append<uint16>(Wave, static_cast<uint16>(NumChannels));
		Append<uint32>(Wave, SampleRate);
		Append<uint32>(Wave, SampleRate * BlockAlign);
		Append<uint16>(Wave, BlockAlign);
		Append<uint16>(Wave, 16);
		Wave.Append(reinterpret_cast<const uint8*>("data"), 4);
		Append<uint32>(Wave, DataSize);
		for (int32 Frame = 0; Frame < NumFrames; ++Frame)
		{
			for (int32 Channel = 0; Channel < NumChannels; ++Channel)
			{
				Append<int16>(Wave, SampleValue(Channel, Frame));
			}
		}
		return Wave;
	}

	USoundWave* Import(int32 NumChannels, ESoundAssetCompressionType Codec, ESoundWaveLoadingBehavior LoadingBehavior)
	{
		const FString Name = FString::Printf(TEXT("SW_CookGuard_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
		const FString File = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / Name + TEXT(".wav"));
		if (!FFileHelper::SaveArrayToFile(MakeWave(NumChannels), *File))
		{
			AddError(TEXT("Couldn't write the test wave"));
			return nullptr;
		}
		TempFiles.Add(File);

		UPackage* Package = CreatePackage(*(FString(TEXT("/Game/SoundWaveCookGuardSpec/")) + Name));
		USoundWave* Wave = FModuleManager::LoadModuleChecked<IAudioEditorModule>("AudioEditor").ImportSoundWave(Package, Name, File);
		Created.Add(Wave);
		if (Wave == nullptr)
		{
			AddError(TEXT("Couldn't import the test wave"));
			return nullptr;
		}

		Wave->LoadingBehavior = LoadingBehavior;
		Wave->SetSoundAssetCompressionType(Codec);
		// Changing the compression type regenerates the GUID, and the GUID is part of the key.
		Wave->CompressedDataGuid = FGuid(
			0xC00C6A2D, static_cast<uint32>(NumChannels), static_cast<uint32>(Codec), static_cast<uint32>(LoadingBehavior));
		return Wave;
	}

	static FString CaseName(int32 NumChannels, FName Format)
	{
		return FString::Printf(TEXT("%dch_%s"), NumChannels, *Format.ToString());
	}

	void ExpectGolden(const TArray<FGolden>& Goldens, const FString& Case, const FString& Key, const FString& CookedHash)
	{
		const FGolden* Golden = Goldens.FindByPredicate([&Case](const FGolden& Entry) { return Case == Entry.Case; });
		if (Golden == nullptr)
		{
			// On Linux the printed hash is the Linux one, which belongs in LinuxCookedHash for OGG.
			AddError(FString::Printf(
				TEXT("No golden for %s. Current%s: { TEXT(\"%s\"), TEXT(\"%s\"), TEXT(\"%s\") },"), *Case, PLATFORM_LINUX ? TEXT(" (Linux)") : TEXT(""), *Case, *Key, *CookedHash));
			return;
		}

		TestEqual(FString::Printf(TEXT("%s DDC key"), *Case), Key, FString(Golden->Key));
		const bool bUseLinuxHash = PLATFORM_LINUX && Golden->LinuxCookedHash != nullptr;
		const TCHAR* ExpectedHash = bUseLinuxHash ? Golden->LinuxCookedHash : Golden->CookedHash;
		if (FCString::Strlen(ExpectedHash) > 0)
		{
			TestEqual(FString::Printf(TEXT("%s cooked bytes%s"), *Case, bUseLinuxHash ? TEXT(" (LinuxCookedHash)") : TEXT("")), CookedHash, FString(ExpectedHash));
		}
	}

	// Codec only sets up the wave; Format is what gets cooked. Ogg has no compression type of its own.
	void CheckInline(int32 NumChannels, FName Format, ESoundAssetCompressionType Codec)
	{
		USoundWave* Wave = Import(NumChannels, Codec, ESoundWaveLoadingBehavior::ForceInline);
		if (Wave == nullptr)
		{
			return;
		}

		const FPlatformAudioCookOverrides* Overrides = USoundWave::GetPlatformCompressionOverridesForCurrentPlatform();
		// Held through the interface, like the DDC holds it: the compressor's own destructor isn't exported.
		const FName HashedFormat = USoundWave::GetPlatformSpecificFormat(Format, Overrides);
		const TUniquePtr<FDerivedDataPluginInterface> Compressor(
			new FDerivedAudioDataCompressor(Wave, Format, HashedFormat, Overrides, USoundWave::GetRunningPlatform()));

		// Build directly rather than through the DDC, so a cached result can't hide a change in the encoder.
		TArray<uint8> Cooked;
		if (!Compressor->Build(Cooked) || Cooked.IsEmpty())
		{
			AddError(FString::Printf(TEXT("%s didn't cook"), *CaseName(NumChannels, Format)));
			return;
		}

		const FString Key = FString::Printf(
			TEXT("%s_%s_%s"), Compressor->GetPluginName(), Compressor->GetVersionString(), *Compressor->GetPluginSpecificCacheKeySuffix());
		const FString CookedHash = FString::Printf(TEXT("%016llx"), FXxHash64::HashBuffer(Cooked.GetData(), Cooked.Num()).Hash);
		ExpectGolden(InlineGoldens, CaseName(NumChannels, Format), Key, CookedHash);
	}

	void CheckStreamed(int32 NumChannels, ESoundAssetCompressionType Codec)
	{
		USoundWave* Wave = Import(NumChannels, Codec, ESoundWaveLoadingBehavior::LoadOnDemand);
		if (Wave == nullptr)
		{
			return;
		}

		if (!Wave->IsStreaming())
		{
			AddWarning(TEXT("Streaming is disabled in this editor (au.editor.ForceAudioNonStreaming), so the streamed key wasn't checked"));
			return;
		}

		Wave->CachePlatformData(false /* bAsyncCache */);
		const FString Key = Wave->GetSoundWaveProxy()->GetSoundWaveDataRef()->GetDerivedDataKey();
		ExpectGolden(StreamedGoldens, CaseName(NumChannels, Audio::ToName(Codec)), Key, TEXT("-"));
	}

END_DEFINE_SPEC(FSoundWaveCookGuardSpec)

void FSoundWaveCookGuardSpec::Define()
{
	AfterEach([this]()
	{
		TArray<UObject*> ToDelete;
		for (const TWeakObjectPtr<USoundWave>& Wave : Created)
		{
			if (Wave.IsValid())
			{
				ToDelete.Add(Wave.Get());
			}
		}
		ObjectTools::ForceDeleteObjects(ToDelete, false /* bShowConfirmation */);
		Created.Reset();

		for (const FString& File : TempFiles)
		{
			IFileManager::Get().Delete(*File);
		}
		TempFiles.Reset();
	});

	struct FInlineCodec
	{
		FName Format;
		ESoundAssetCompressionType Codec;
	};

	static const FInlineCodec InlineCodecs[] =
	{
		{ Audio::NAME_PCM, ESoundAssetCompressionType::PCM },
		{ Audio::NAME_ADPCM, ESoundAssetCompressionType::ADPCM },
		{ Audio::NAME_BINKA, ESoundAssetCompressionType::BinkAudio },
		{ Audio::NAME_RADA, ESoundAssetCompressionType::RADAudio },
		{ Audio::NAME_OPUS, ESoundAssetCompressionType::Opus },
		{ Audio::NAME_OGG, ESoundAssetCompressionType::ProjectDefined },
	};

	Describe(TEXT("Inline"), [this]()
	{
		for (const int32 NumChannels : { 1, 2, 6 })
		{
			for (const FInlineCodec& Inline : InlineCodecs)
			{
				It(CaseName(NumChannels, Inline.Format), [this, NumChannels, Inline]()
				{
					CheckInline(NumChannels, Inline.Format, Inline.Codec);
				});
			}
		}
	});

	Describe(TEXT("Streamed"), [this]()
	{
		static const ESoundAssetCompressionType StreamedCodecs[] =
		{
			ESoundAssetCompressionType::BinkAudio,
			ESoundAssetCompressionType::RADAudio,
			ESoundAssetCompressionType::ADPCM,
		};
		for (const ESoundAssetCompressionType Codec : StreamedCodecs)
		{
			It(CaseName(2, Audio::ToName(Codec)), [this, Codec]()
			{
				CheckStreamed(2, Codec);
			});
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS && PLATFORM_CPU_X86_FAMILY
