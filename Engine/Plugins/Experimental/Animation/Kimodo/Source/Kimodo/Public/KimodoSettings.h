// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "KimodoSettings.generated.h"

// BH-RULE: The EKimodoDevice, Device, and bKeepTextEncoderInSystemRam renames deliberately ship
// without CoreRedirects: nothing outside this experimental plugin references the retired reflected
// names, so reflection-level backward compatibility is not required.

// Compute device the Kimodo diffusion model loads and generates on. GPU (CUDA) is far faster. CPU works but is
// much slower and computes in fp32 since CPU bf16 is unreliable, while a quantized text encoder keeps its packed storage.
UENUM(BlueprintType)
enum class EKimodoModelPlacement : uint8
{
	Gpu UMETA(DisplayName="GPU (CUDA)"),
	Cpu UMETA(DisplayName="CPU"),
};

// Residency of the Llama text encoder when the Kimodo model runs on the GPU. It turns each prompt
// into one small vector. Text Encoder Precision sets how much memory that costs in either pool.
UENUM(BlueprintType)
enum class EKimodoTextEncoderPlacement : uint8
{
	Gpu UMETA(DisplayName="GPU (VRAM)"),
	SystemRam UMETA(DisplayName="System RAM (encode on GPU)"),
	Cpu UMETA(DisplayName="CPU (encode on CPU)"),
};

// Weight precision of the 8B Llama text encoder. NF4 packs its decoder linear layers with the
// plugin's own PyTorch quantizer, leaving the token embeddings and norms alone.
UENUM(BlueprintType)
enum class EKimodoTextEncoderPrecision : uint8
{
	Full UMETA(DisplayName="Full (bf16 or fp32)"),
	Nf4 UMETA(DisplayName="4 bit (NF4)"),
};

// Per-user Kimodo settings, stored in EditorPerProjectUserSettings.ini so each developer can
// configure their own Hugging Face token without affecting the shared project config.
UCLASS(config=EditorPerProjectUserSettings, meta=(DisplayName="Kimodo"))
class KIMODO_API UKimodoSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	// Surface under Editor Preferences > Plugins > Kimodo because the value is per-user.
	// Project Settings would imply a shared, checked-in value.
	virtual FName GetContainerName() const override
	{
		return TEXT("Editor");
	}

	virtual FName GetCategoryName() const override
	{
		return TEXT("Plugins");
	}

	virtual FName GetSectionName() const override
	{
		return TEXT("Kimodo");
	}

	virtual FText GetSectionText() const override;
	virtual FText GetSectionDescription() const override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;

	// Migrates the retired Device ini key onto ModelPlacement, so an upgrading user without a CUDA
	// GPU keeps a working CPU setup.
	virtual void PostInitProperties() override;

	// Hugging Face read token, used to download the gated text encoder on the first Generate.
	// Leave blank to fall back to the HF_TOKEN env var or ~/.cache/huggingface/token.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, config, Category="Authentication",
		meta=(PasswordField=true, DisplayName="Hugging Face Token",
			ToolTip=
			"Read access token from https://huggingface.co/settings/tokens. Needs access to meta-llama/Meta-Llama-3-8B-Instruct. Leave blank to use HF_TOKEN env var or ~/.cache/huggingface/token instead."
		))
	FString HuggingFaceToken;

	// Compute device for the diffusion model. GPU is the normal choice. CPU is a fallback.
	// Changing it shuts the worker down, so the next generation reloads with the right dtype.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, config, Category="Performance",
		meta=(DisplayName="Kimodo Model Placement",
			ToolTip=
			"Where the Kimodo diffusion model loads and generates.\n\nGPU (CUDA): the normal choice. Diffusion runs on CUDA and a typical generation completes in seconds. The text encoder lives wherever Text Encoder Placement puts it.\n\nCPU: fallback for machines without a CUDA GPU, or to leave the GPU free for other work. The whole pipeline loads in system RAM, where a full precision text encoder upcasts to fp32 while a quantized one keeps its packed size, and a typical generation takes minutes instead of seconds."
		))
	EKimodoModelPlacement ModelPlacement = EKimodoModelPlacement::Gpu;

	// Residency of the 8B text encoder for a GPU run. It turns each prompt into one small vector.
	// Defaults to CPU so the GPU only holds the diffusion model, at the cost of slower encodes.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, config, Category="Performance",
		meta=(DisplayName="Text Encoder Placement", EditCondition="ModelPlacement == EKimodoModelPlacement::Gpu",
			ToolTip=
			"Where the Llama 3 text encoder lives and encodes. It produces one small vector per description. Text Encoder Precision sets how large it is in whichever pool holds it.\n\nGPU (VRAM): fastest. The encoder stays resident in VRAM alongside the diffusion model and encodes every generation's description.\n\nSystem RAM (encode on GPU): the encoder is held in system RAM and copied to the GPU only to encode a new description, then copied back. Encoded descriptions are cached, so repeats skip the round trip. Cuts resident VRAM sharply, but the encode itself still needs the full VRAM peak. Costs a few seconds whenever the description changes.\n\nCPU (encode on CPU): the encoder loads and encodes on the CPU, so the GPU only holds the ~1 GB diffusion model. At full precision this is the most expensive option in system RAM because it loads fp32. Encoded descriptions are cached, but a new description takes noticeably longer to encode.\n\nIgnored when Kimodo Model Placement is CPU."
		))
	EKimodoTextEncoderPlacement TextEncoderPlacement = EKimodoTextEncoderPlacement::Cpu;

	// Weight precision of the text encoder. Quantizing shrinks it several times over at a small cost
	// in embedding fidelity, so a given description generates slightly different motion per mode.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, config, Category="Performance",
		meta=(DisplayName="Text Encoder Precision",
			ToolTip=
			"Weight precision of the 8B Llama 3 text encoder. Changing it shuts the worker down so its memory frees at once, and the next Generate reloads at the new precision. Quantizing shifts the description embedding, so the same description and seed give slightly different motion in each mode.\n\nFigures are the memory the driver charges, including the pool the allocator retains.\n\n4 bit (NF4): the default. About 6 GB, and it packs the weights in system memory first, so VRAM never rises above that figure even while loading. Encodes as fast as full precision. The embedding drifts slightly, which keeps the ordering between descriptions but does move the conditioning.\n\nFull: no quantization. About 16 GB, and roughly double when a CPU placement forces fp32. The exact reference to compare motion quality against.\n\nFalls back to full precision in the rare case the quantization step fails."
		))
	EKimodoTextEncoderPrecision TextEncoderPrecision = EKimodoTextEncoderPrecision::Nf4;

	// Drop the model from the worker after a spell of inactivity, freeing its VRAM and system RAM
	// for the rest of the machine. On by default so stepping away frees the memory automatically.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, config, Category="Performance",
		meta=(DisplayName="Unload Model When Idle",
			ToolTip=
			"When enabled, the inference worker completely drops the Kimodo model and its text encoder after the idle timeout below (a full unload, not a park on CPU), releasing all VRAM and system RAM they hold in the current placements. The next Generate reloads them from the local Hugging Face cache, which takes appreciably longer than a warm generation. Disable to keep everything resident until you use Unload Kimodo Model from the menu."
		))
	bool bUnloadModelWhenIdle = true;

	// Minutes of no generation before the idle unload fires. Long enough that a normal edit and
	// regenerate loop never pays the reload, short enough that stepping away frees the GPU.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, config, Category="Performance",
		meta=(DisplayName="Idle Unload Minutes", EditCondition="bUnloadModelWhenIdle",
			ClampMin="1", UIMin="1", UIMax="60",
			ToolTip=
			"Minutes without a generation before the worker drops the model. A typical edit and regenerate loop never idles this long, so the reload cost is only paid after stepping away."
		))
	int32 IdleUnloadMinutes = 15;

	// Idle timeout in seconds for the worker, or 0 when idle unloading is off. The worker takes
	// seconds because it compares against a monotonic clock.
	double GetIdleUnloadSeconds() const
	{
		return bUnloadModelWhenIdle ? static_cast<double>(FMath::Max(IdleUnloadMinutes, 1)) * 60.0 : 0.0;
	}

	// Placement the current settings actually produce. TextEncoderPlacement is only meaningful when
	// the model runs on the GPU; a CPU model placement already has the encoder in system RAM.
	EKimodoTextEncoderPlacement GetEffectiveTextEncoderPlacement() const
	{
		return ModelPlacement == EKimodoModelPlacement::Gpu ? TextEncoderPlacement : EKimodoTextEncoderPlacement::Cpu;
	}

	// Token kimodo_generate reads from the request to pick the encoder's weight precision. The worker
	// resolves an unknown value back to its own default, so these must match its accepted spellings.
	static const TCHAR* GetTextEncoderPrecisionToken(EKimodoTextEncoderPrecision Precision)
	{
		switch (Precision)
		{
		case EKimodoTextEncoderPrecision::Full:
			return TEXT("full");
		case EKimodoTextEncoderPrecision::Nf4:
		default:
			return TEXT("nf4");
		}
	}

	// Text encoder footprint in GB, rounded up from measurement. bFullPrecisionLoadsFp32 covers the CPU
	// encode, which doubles the full precision size but leaves a quantized encoder unchanged.
	static uint64 GetTextEncoderFootprintGB(EKimodoTextEncoderPrecision Precision, bool bFullPrecisionLoadsFp32);

	// Short precision name for status text, for example "4 bit".
	static FText GetTextEncoderPrecisionDisplayText(EKimodoTextEncoderPrecision Precision);

	// Directory the worker caches the merged, quantized Llama 3 text encoder in, keyed per
	// configuration underneath. Full precision loads never cache, since only the quantization pass
	// makes the artifact cheaper to read than the original weights. Lives under Intermediate: the
	// artifact derives from the gated Llama 3 weights, licensed for local use, never redistributed.
	static FString GetTextEncoderCacheDir();

	// Total bytes the text encoder cache occupies, or 0 when nothing is cached.
	static uint64 GetTextEncoderCacheSizeBytes();

	// Cache size as a two decimal memory string, for example "5.63 GB", shared by the menu label
	// and the clear log so both report the same figure.
	static FText GetTextEncoderCacheSizeText(uint64 CacheSizeBytes);

	// Delete the text encoder cache. Cancels every generation and shuts the workers down first, since a
	// resident worker may hold the files open. The next generation rebuilds it.
	static void ClearTextEncoderCache();

	// Delete the text encoder cache folder without stopping the worker, which the caller must have done.
	// Returns whether the folder is gone.
	static bool DeleteTextEncoderCache();

#if WITH_DEV_AUTOMATION_TESTS
	// Points the text encoder cache at another directory while a test runs. An empty path restores the real one.
	static void SetTextEncoderCacheDirOverrideForTests(const FString& CacheDir);
#endif

	// Show a modal error dialog with selectable body text and clickable hyperlinks for any URLs.
	// Intended for surfacing user-actionable errors (configuration, auth) from Python.
	UFUNCTION(BlueprintCallable, Category="Kimodo")
	static void ShowErrorDialog(const FText& Title, const FText& Message);
};
