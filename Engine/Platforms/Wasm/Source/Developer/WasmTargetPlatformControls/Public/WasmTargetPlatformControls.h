// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Controls of the Wasm target platform. Textures cook to the desktop BC formats
// (desktop browsers expose texture-compression-bc). Devices: the default browser and each installed named browser (UE59
// WasmLocalBrowserDevice.h). The cook flavor Wasm_ASTC (FWasmASTCTargetPlatformControls below) cooks the
// same game with its textures in ASTC, for browsers that expose texture-compression-astc and not BC (most phones).

#pragma once

#include "CoreMinimal.h"
#include "Common/TargetPlatformControlsBase.h"
#include "WasmPlatformProperties.h"
#include "WasmLocalBrowserDevice.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#if WITH_ENGINE
#include "TextureResource.h"
#include "Engine/Texture.h"
#include "Engine/Texture2D.h"
#include "Engine/Texture2DArray.h"
#include "Engine/TextureLODSettings.h"
#include "EngineLogs.h"
#include "HAL/IConsoleManager.h"
#endif

#define LOCTEXT_NAMESPACE "FWasmTargetPlatformControls"

class FWasmTargetPlatformControls : public TTargetPlatformControlsBase<FWasmPlatformProperties<false>>
{
public:
	typedef TTargetPlatformControlsBase<FWasmPlatformProperties<false>> TSuper;

	explicit FWasmTargetPlatformControls(ITargetPlatformSettings* InSettings)
		: FWasmTargetPlatformControls(InSettings, TEXT(""))
	{
	}

protected:
	/** A cook flavor of the platform ("ASTC": the target platform Wasm_ASTC). Its platform info needs the vanilla one created
	 *  first (PlatformInfo.cpp), so the module adds a flavor after the vanilla platform */
	FWasmTargetPlatformControls(ITargetPlatformSettings* InSettings, const TCHAR* CookFlavor)
		: TSuper(new PlatformInfo::FTargetPlatformInfo(TEXT("Wasm"), EBuildTargetType::Game, CookFlavor), InSettings)
	{
	}

public:
	virtual FString PlatformName() const override { return this->PlatformInfo->Name.ToString(); }
	virtual void EnableDeviceCheck(bool OnOff) override {}
	virtual FString CookingDeviceProfileName() const override { return TEXT("Wasm"); }
	virtual bool AddDevice(const FString& DeviceName, bool bDefault) override { return false; }
	virtual bool AddDevice(const FString& DeviceName, const FString& DeviceUserFriendlyName, const FString& Username, const FString& Password, bool bDefault) override { return false; }
	// Local Browser (the default) and the named browsers found installed (Launch On / the Project
	// Launcher run UAT's Wasm RunClient on the chosen one)
	virtual void GetAllDevices(TArray<ITargetDevicePtr>& OutDevices) const override
	{
		OutDevices.Reset();
		for (const TSharedPtr<FWasmLocalBrowserDevice, ESPMode::ThreadSafe>& Device : Browsers())
		{
			OutDevices.Add(Device);
		}
	}
	virtual bool GenerateStreamingInstallManifest(const TMultiMap<FString, int32>& PakchunkMap, const TSet<int32>& PakchunkIndicesInUse) const override { return true; }
	virtual ITargetDevicePtr GetDefaultDevice() const override { return Browsers()[0]; }
	virtual ITargetDevicePtr GetDevice(const FTargetDeviceId& DeviceId) override
	{
		for (const TSharedPtr<FWasmLocalBrowserDevice, ESPMode::ThreadSafe>& Device : Browsers())
		{
			if (DeviceId == Device->GetId())
			{
				return Device;
			}
		}
		return nullptr;
	}
	virtual bool IsSdkInstalled(bool bProjectHasCode, FString& OutDocumentationPath) const override
	{
		// The same lookup as UBT (WasmPlatformSDK.cs GetEmsdkRoot), no machine path: WASM_EMSDK_ROOT, else
		// EMSDK, else $(UE_SDKS_ROOT)/Host<OS>/Wasm/<version>. Not found: the editor shows the setup page named here.
		OutDocumentationPath = TEXT("Engine/Platforms/Wasm/Docs/PageContract.md#setting-up-the-sdk");
		return !FindEmsdkRoot().IsEmpty();
	}
	static FString FindEmsdkRoot()
	{
		static const TCHAR* EmscriptenVersion = TEXT("6.0.10"); // Wasm_SDK.json MainVersion
		for (const TCHAR* Var : { TEXT("WASM_EMSDK_ROOT"), TEXT("EMSDK") })
		{
			const FString Root = FPlatformMisc::GetEnvironmentVariable(Var).TrimStartAndEnd();
			if (!Root.IsEmpty())
			{
				return FPaths::DirectoryExists(Root) ? Root : FString();
			}
		}
		const FString SdksRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UE_SDKS_ROOT")).TrimStartAndEnd();
		if (SdksRoot.IsEmpty())
		{
			return FString();
		}
		const TCHAR* Host = PLATFORM_WINDOWS ? TEXT("HostWin64") : (PLATFORM_MAC ? TEXT("HostMac") : TEXT("HostLinux"));
		// The version folder itself, else its Emscripten subfolder (the AutoSDK layout), like UBT's GetAutoSdkEmsdkRoot
		const FString VersionDir = FPaths::Combine(SdksRoot, Host, TEXT("Wasm"), EmscriptenVersion);
		for (const FString& Candidate : { VersionDir, FPaths::Combine(VersionDir, TEXT("Emscripten")) })
		{
			if (FPaths::FileExists(FPaths::Combine(Candidate, TEXT(".emscripten"))))
			{
				return Candidate;
			}
		}
		return FString();
	}
	virtual bool SupportsVariants() const override { return false; }

private:
	/** Made once, on first use (the device list does not change while the editor runs); [0] is Local Browser */
	const TArray<TSharedPtr<FWasmLocalBrowserDevice, ESPMode::ThreadSafe>>& Browsers() const
	{
		FScopeLock Lock(&BrowsersLock);
		if (BrowserDevices.IsEmpty())
		{
			BrowserDevices.Add(MakeShared<FWasmLocalBrowserDevice, ESPMode::ThreadSafe>(*this, FWasmLocalBrowserDevice::DefaultDeviceName(), TEXT("Local Browser (default)")));
			for (const TCHAR* Name : { TEXT("Chrome"), TEXT("Edge"), TEXT("Firefox"), TEXT("Chromium") })
			{
				if (!FWasmLocalBrowserDevice::FindBrowser(Name).IsEmpty())
				{
					BrowserDevices.Add(MakeShared<FWasmLocalBrowserDevice, ESPMode::ThreadSafe>(*this, Name, Name));
				}
			}
		}
		return BrowserDevices;
	}
	mutable FCriticalSection BrowsersLock;
	mutable TArray<TSharedPtr<FWasmLocalBrowserDevice, ESPMode::ThreadSafe>> BrowserDevices;

public:
	virtual float GetVariantPriority() const override { return 1.0f; }

#if WITH_ENGINE
	virtual void GetTextureFormats(const UTexture* InTexture, TArray<TArray<FName>>& OutFormats) const override
	{
		if (this->AllowAudioVisualData())
		{
			// The standard (desktop) format names: DXT1/DXT5/BC4/BC5/BC6H/BC7 and the uncompressed ones
			GetDefaultTextureFormatNamePerLayer(OutFormats.AddDefaulted_GetRef(), this->GetTargetPlatformSettings(), this, InTexture, true, 4, true);
		}
	}
#endif
};

/**
 * The Wasm_ASTC cook flavor: the Wasm cook's settings (shader formats, ini platform, device profile) with the texture set in
 * ASTC instead of BC, for browsers whose WebGPU adapter exposes texture-compression-astc and not texture-compression-bc. A
 * project cooks and stages it as its own stage (BuildCookRun -platform=Wasm -cookflavor=ASTC); the Wasm cook is unchanged.
 *
 * WebGPU takes a compressed texture only in whole blocks, so the flavor uses two of TextureFormatASTC's block sizes, its
 * default size and its HQ size ("by size" values: CookerSettings DefaultASTCQualityBySize / -astcqualitybysize and
 * DefaultASTCQualityBySizeHQ / -astcqualitybysizehq; UAT sets 2 (8x8) and 4 (4x4) for the flavor, see WasmPlatformASTC), and
 * 6x6 only for a DXT5n normal map (below). A block size is used only where WholeBlocks (below) finds whole blocks of it at the
 * sizes the GPU texture can start at; its comment says which sizes those are. This is the one statement of the rule:
 * - what the BC set cooks as DXT1, DXT5, AutoDXT or BC4 takes the default size where it fits, else the HQ size;
 * - of those, an alpha texture (BC4, which the BC set gives TC_Alpha) or a UI texture (TEXTUREGROUP_UI) takes the HQ size
 *   instead where the HQ size fits and is finer than the default size, so the preference never makes it coarser or
 *   uncompressed; a virtual texture keeps its name, since it is built at 4x4 whatever the name;
 * - BC7 and the normal maps (BC5) take the HQ size as ASTC_RGBA_HQ (x and y in red and green, which the normal unpack reads as
 *   from BC5; TextureFormatASTC's normal-map names are 6x6);
 * - HDR (BC6H) takes the platform's fallback (cook.FallbackForASTCHDRProfile): RGBA16F, or ASTC_RGB at the default size where
 *   it fits, else the HQ size; UI textures included;
 * - a DXT5n normal map (Compat.UseDXT5NormalMaps) cooks as ASTC_NormalAG, whose blocks are always 6x6, where its built size is
 *   whole 6x6 blocks, else uncompressed (BGRA8) with an error;
 * - a texture's own ASTC Compression Quality, where set, is the block size TextureFormatASTC builds for its ASTC name
 *   (GetQualityFormat; a virtual texture is 4x4 whatever it names). It can only demote a name: where that size does not fit,
 *   the texture cooks uncompressed (BGRA8), with a warning; it never compresses a texture that the default or HQ size check
 *   sent to BGRA8, even where its own size would fit;
 * - a texture that takes the HQ size cooks uncompressed (BGRA8) where the HQ size does not fit: with an HQ size of 8x8 where
 *   only 4x4 fits, with an HQ size other than 4x4 or 8x8 unless it is virtual; one that neither size fits cooks uncompressed
 *   too: not whole 4x4 blocks at its built size or at the first resident mip it streams down to;
 * - grayscale textures are uncompressed in the BC set and stay so, and volume textures stay uncompressed (an ASTC volume needs
 *   texture-compression-astc-sliced-3d).
 */
class FWasmASTCTargetPlatformControls : public FWasmTargetPlatformControls
{
public:
	/**
	 * Below the Wasm platform's 1.0, so the Wasm platform is the default variant of each browser device. A browser is a device of
	 * both platforms under one name, so one device service holds the two, and its default variant (what a launch that names no
	 * variant cooks and runs, such as the Project Launcher's Basic Launch) is the one with the higher priority. This flavor is
	 * chosen by name: a Project Launcher custom profile with the Wasm_ASTC platform, or BuildCookRun -cookflavor=ASTC
	 */
	float GetVariantPriority() const override { return 0.5f; }

	explicit FWasmASTCTargetPlatformControls(ITargetPlatformSettings* InSettings)
		: FWasmTargetPlatformControls(InSettings, TEXT("ASTC"))
	{
	}

	/**
	 * The version of this flavor's cooked-texture rules in code. An incremental cook compares it (the cook artifact
	 * WasmASTCTextureRules, WasmTargetPlatformControlsModule.cpp) and cooks a stage made with another value again in full,
	 * because a texture's package records its own data and the config it reads, not this code. Bump it with every change that
	 * can change what a texture cooks to for this flavor: GetTextureFormats, WholeBlocks, Streams, BlockSizeFits and how
	 * QualityBySize reads its values, the flavor's cooking device profile, and any texture size limit in code. A change of a
	 * config value the choice reads (QualityBySize's CookerSettings keys) needs no bump: each texture's package records it.
	 */
	static constexpr int32 CookedTextureRulesVersion = 1;

#if WITH_ENGINE
	virtual void GetTextureFormats(const UTexture* InTexture, TArray<TArray<FName>>& OutFormats) const override
	{
		if (!this->AllowAudioVisualData())
		{
			return;
		}
		// The BC set's names first (with its uncompressed choices: sizes that are not whole 4x4 blocks, UserInterface2D
		// (TC_EditorIcon), HDR, the LUTs)
		TArray<FName>& LayerFormats = OutFormats.AddDefaulted_GetRef();
		GetDefaultTextureFormatNamePerLayer(LayerFormats, this->GetTargetPlatformSettings(), this, InTexture, false, 4, true);

		int32 SizeX = 0, SizeY = 0;
		InTexture->GetBuiltTextureSize(this->GetTargetPlatformSettings(), this, SizeX, SizeY);
		const int32 Fit = WholeBlocks(InTexture, SizeX, SizeY);
		const int32 DefaultSize = QualityBySize(0), HQSize = QualityBySize(1);
		const bool bDefaultFits = BlockSizeFits(DefaultSize, Fit);
		const bool bHQFits = BlockSizeFits(HQSize, Fit);
		// Alpha and UI textures prefer the HQ size where it fits and is finer than the default size (a higher "by size" value is
		// a smaller block): at 8x8 their alpha or single channel (UI edges, alpha-tested shapes) visibly bleeds across block
		// edges. Only the DXT1, DXT5, AutoDXT and BC4 names below take the preference, and not on a virtual texture, which is
		// built at 4x4 whatever its name; every other name keeps its own decision
		const bool bHQFiner = Fit != 2 && bHQFits && HQSize > DefaultSize;
		const bool bUI = InTexture->LODGroup == TEXTUREGROUP_UI;

		static const FName NameDXT1(TEXT("DXT1")), NameDXT5(TEXT("DXT5")), NameAutoDXT(TEXT("AutoDXT"));
		static const FName NameBC4(TEXT("BC4")), NameBC5(TEXT("BC5")), NameBC6H(TEXT("BC6H")), NameBC7(TEXT("BC7")), NameDXT5n(TEXT("DXT5n"));
		static const FName NameASTC_NormalAG(TEXT("ASTC_NormalAG"));
		static const FName NameBGRA8(TEXT("BGRA8"));
		static const FName NameASTC_RGB(TEXT("ASTC_RGB")), NameASTC_RGBA(TEXT("ASTC_RGBA")), NameASTC_RGBAuto(TEXT("ASTC_RGBAuto"));
		static const FName NameASTC_RGBA_HQ(TEXT("ASTC_RGBA_HQ"));
		const FName HQOrUncompressed = bHQFits ? NameASTC_RGBA_HQ : NameBGRA8;
		bool bUncompressedForFit = false, bUncompressedForHQSize = false, bUncompressedDXT5n = false;
		for (FName& Name : LayerFormats)
		{
			const FName BCName = Name;
			if (Name == NameDXT1 || Name == NameBC4)
			{
				// (BC4 is one channel, replicated to RGB by the build; ASTC has no single-channel format. The BC set gives BC4 to a
				// TC_Alpha layer only, so the alpha preference follows each layer's own setting)
				Name = bDefaultFits && !(bHQFiner && (bUI || BCName == NameBC4)) ? NameASTC_RGB : HQOrUncompressed;
			}
			else if (Name == NameDXT5)
			{
				Name = bDefaultFits && !(bHQFiner && bUI) ? NameASTC_RGBA : HQOrUncompressed;
			}
			else if (Name == NameAutoDXT)
			{
				Name = bDefaultFits && !(bHQFiner && bUI) ? NameASTC_RGBAuto : HQOrUncompressed;
			}
			else if (Name == NameBC7 || Name == NameBC5)
			{
				Name = HQOrUncompressed;
			}
			else if (Name == NameDXT5n)
			{
				// A project with Compat.UseDXT5NormalMaps (off on Wasm by default) unpacks normal maps from alpha and green.
				// TextureFormatASTC writes that layout only as ASTC_NormalAG, whose blocks are always 6x6: WebGPU takes it for a
				// built size of whole 6x6 blocks. Any other size has no ASTC or uncompressed format in that layout here, so it
				// cooks uncompressed with an error naming the texture (its normals would unpack wrongly).
				const bool bWhole6x6 = SizeX % 6 == 0 && SizeY % 6 == 0;
				Name = bWhole6x6 ? NameASTC_NormalAG : NameBGRA8;
				bUncompressedDXT5n |= !bWhole6x6;
			}
			else if (Name == NameBC6H)
			{
				// WebGPU has no ASTC HDR: the platform's fallback (cook.FallbackForASTCHDRProfile: ASTC_RGB, or RGBA16F). Where the
				// default size does not fit, ASTC_RGB's place is taken by ASTC_RGBA_HQ, which keeps a transparent source alpha that
				// BC6H drops (TextureFormatASTC has no RGB name at the HQ size)
				const FName Fallback = this->GetTargetPlatformSettings()->GetFallbackASTCHDR();
				Name = Fallback == NameASTC_RGB && !bDefaultFits ? HQOrUncompressed : Fallback;
			}
			// A compressed name made uncompressed: no block size fits where the texture can start, else the HQ size does not fit
			if (Name == NameBGRA8 && BCName != NameBGRA8 && BCName != NameDXT5n)
			{
				bUncompressedForFit |= Fit < 0;
				bUncompressedForHQSize |= Fit >= 0;
			}
		}
		// Each once per texture and cook session (the cook asks for a texture's formats several times)
		if (bUncompressedDXT5n && FirstReportThisCook(InTexture, TEXT("DXT5n")))
		{
			UE_LOG(LogTexture, Error, TEXT("Wasm_ASTC: %s is a DXT5n normal map (Compat.UseDXT5NormalMaps) of %dx%d, which no ASTC format the web GPU API takes can hold in that layout (whole 6x6 blocks only): cooked as BGRA8, its normals will unpack wrongly; turn Compat.UseDXT5NormalMaps off for this flavor"),
				*InTexture->GetPathName(), SizeX, SizeY);
		}
		if (bUncompressedForFit && FirstReportThisCook(InTexture, TEXT("Fit")))
		{
			UE_LOG(LogTexture, Display, TEXT("Wasm_ASTC: %s (built %dx%d) is not whole 4x4 blocks at its built size or at the first resident mip it streams down to: cooked as BGRA8"),
				*InTexture->GetPathName(), SizeX, SizeY);
		}
		if (bUncompressedForHQSize && FirstReportThisCook(InTexture, TEXT("HQSize")))
		{
			UE_LOG(LogTexture, Display, TEXT("Wasm_ASTC: %s (built %dx%d) takes the HQ ASTC size, \"by size\" value %d, which WebGPU cannot take for it (%s): cooked as BGRA8"),
				*InTexture->GetPathName(), SizeX, SizeY, HQSize, FitText(Fit));
		}

#if WITH_EDITORONLY_DATA
		// A texture's own ASTC Compression Quality is the block size TextureFormatASTC builds for the ASTC names above
		// (GetQualityFormat). It can only demote a name: one whose size WebGPU cannot take cooks uncompressed, with a warning; a
		// name the checks above already sent to BGRA8 stays BGRA8, even where this size would fit.
		const bool bQualityFits = InTexture->CompressionQuality == TCQ_Default || BlockSizeFits(int32(InTexture->CompressionQuality) - 1, Fit);
		if (!bQualityFits)
		{
			bool bUncompressedForQuality = false;
			for (FName& Name : LayerFormats)
			{
				if (Name == NameASTC_RGB || Name == NameASTC_RGBA || Name == NameASTC_RGBAuto || Name == NameASTC_RGBA_HQ)
				{
					Name = NameBGRA8;
					bUncompressedForQuality = true;
				}
			}
			if (bUncompressedForQuality && FirstReportThisCook(InTexture, TEXT("Quality")))
			{
				UE_LOG(LogTexture, Warning, TEXT("Wasm_ASTC: %s (built %dx%d) has an ASTC Compression Quality whose block size WebGPU cannot take for it (%s): cooked as BGRA8"),
					*InTexture->GetPathName(), SizeX, SizeY, FitText(Fit));
			}
		}
#endif
	}

	/** A new cook session reports each texture's fallbacks again (FirstReportThisCook) */
	virtual void InitializeForCook() override
	{
		FWasmTargetPlatformControls::InitializeForCook();
		FScopeLock Lock(&ReportedLock);
		Reported.Reset();
	}

private:
	/** Whether this is the first report of Reason for this texture since the cook session started (InitializeForCook) */
	bool FirstReportThisCook(const UTexture* InTexture, const TCHAR* Reason) const
	{
		bool bReported = false;
		FScopeLock Lock(&ReportedLock);
		Reported.Add(FString::Printf(TEXT("%s %s"), Reason, *InTexture->GetPathName()), &bReported);
		return !bReported;
	}
	mutable FCriticalSection ReportedLock;
	mutable TSet<FString> Reported;

	/** Which block sizes fit a texture, for a log line (WholeBlocks' result; a virtual texture's is never logged) */
	static const TCHAR* FitText(int32 Fit)
	{
		return Fit < 0 ? TEXT("no block size fits") : (Fit == 0 ? TEXT("only 4x4 fits") : TEXT("8x8 and 4x4 fit"));
	}

	/**
	 * Which block sizes are whole blocks at the sizes this texture's GPU texture can start at (WebGPU checks the size a texture is
	 * created at; its smaller mips may be partial blocks). Returns 2 for a virtual texture (any size), 1 where 8x8 and 4x4 fit, 0
	 * where only 4x4 fits, -1 where neither does (the class comment says what each result cooks as):
	 * - a CPU-available 2D texture (the LTC and energy tables GEngine reads) gets a 4x4 placeholder in its cooked format: 4x4;
	 * - a virtual texture (as the texture build decides it) always fits: TextureFormatASTC builds it at 4x4 whatever the name's
	 *   size, so no size test applies to it;
	 * - a texture that streams (Streams) can start at any mip down to its first resident mip: the cooker writes the last
	 *   UTexture::GetStaticMinTextureResidentMipCount() mips inline (7 by default; SerializePlatformData), the run time never
	 *   creates it below them (UTexture::GetResourcePostInitState), and the engine aligns the first of them to 4x4 blocks only for
	 *   DXT (GetNumNonStreamingMipsDirect). Its size is a power of two, so a block size fits when that mip's shorter side is at
	 *   least one block: with 7 mips, 8x8 when the longer side is at most 8 times the shorter, 4x4 when it is at most 16 times
	 *   the shorter or at most 64;
	 * - a texture that does not stream is judged at its built size: 4x4 where it is whole 4x4 blocks (the BC set already holds
	 *   compressed names to that, except a CPU-available texture's); 8x8 where it is a power of two of at least 8 on both sides,
	 *   unless a one-mip 2D texture has a Downscale, which keeps only multiples of 4, and, for a texture with mips, only where the
	 *   longer side is at most 8 times the shorter. A one-mip texture always starts at its built size. One with mips starts lower
	 *   where the device profile a browser gets (not the cooking one, Wasm) gives its texture group a MaxLODSize below its built
	 *   size, or where it is a UI texture and r.UITextureLODBias is set (UTextureLODSettings::CalculateLODBias,
	 *   UTexture::GetResourcePostInitState); the cook cannot tell which profile that is. The 8:1 limit keeps 8x8 whole while such
	 *   a start keeps a longer side of 64 texels or more. The 4x4 result has no such guard (a size that is not a power of two, a
	 *   side under 8, or a longer shape), the same as the BC set's DXT formats, which also need whole 4x4 blocks; the engine's
	 *   Wasm device profiles set no texture LOD groups.
	 */
	int32 WholeBlocks(const UTexture* InTexture, int32 SizeX, int32 SizeY) const
	{
		// As GetTextureBuildSettings decides it: virtual when streamed as one and the platform has virtual texturing, or required;
		// a CPU-available 2D texture is not, unless required
#if WITH_EDITORONLY_DATA
		const bool bRequiresVirtual = InTexture->RequiresVirtualTexturing();
#else
		const bool bRequiresVirtual = false;
#endif
		const bool bCPU = InTexture->Availability == ETextureAvailability::CPU && InTexture->GetTextureClass() == ETextureClass::TwoD;
		const bool bVirtual = ((InTexture->VirtualTextureStreaming && UTexture::IsVirtualTexturingEnabled(this->GetTargetPlatformSettings())) || bRequiresVirtual)
			&& !(bCPU && !bRequiresVirtual);
		if (bVirtual)
		{
			return 2;
		}
		if (bCPU)
		{
			return 0;
		}
		if (SizeX % 4 != 0 || SizeY % 4 != 0)
		{
			return -1;
		}
#if WITH_EDITORONLY_DATA
		const bool bPowerOfTwo = FMath::IsPowerOfTwo(SizeX) && FMath::IsPowerOfTwo(SizeY);
		const UTextureLODSettings& LODSettings = this->GetTargetPlatformSettings()->GetTextureLODSettings();
		TextureMipGenSettings MipGen = TMGS_FromTextureGroup;
		float Sharpen = 0.f;
		uint32 KernelSize = 0;
		bool bDownsampleWithAverage = false, bSharpenWithoutColorShift = false, bBorderColorBlack = false;
		LODSettings.GetMipGenSettings(*InTexture, MipGen, Sharpen, KernelSize, bDownsampleWithAverage, bSharpenWithoutColorShift, bBorderColorBlack);
		if (!Streams(InTexture, MipGen, bPowerOfTwo))
		{
			if (!bPowerOfTwo || SizeX < 8 || SizeY < 8)
			{
				return 0;
			}
			if (MipGen != TMGS_NoMipmaps)
			{
				// A texture with mips that does not stream can still start below its built size (see above): 8x8 only where the
				// longer side is at most 8 times the shorter, which keeps a start with a longer side of 64 texels whole
				return FMath::Max(SizeX, SizeY) <= 8 * FMath::Min(SizeX, SizeY) ? 1 : 0;
			}
			if (InTexture->GetTextureClass() != ETextureClass::TwoD)
			{
				return 1;
			}
			// As UTextureLODSettings::GetDownscaleOptions: the texture's per-platform value, else its group's
			float Downscale = InTexture->Downscale.GetValueForPlatform(*this->GetTargetPlatformSettings()->IniPlatformName());
			if (Downscale < 1.f)
			{
				Downscale = FMath::Clamp(LODSettings.GetTextureLODGroup(TextureGroup(InTexture->LODGroup.GetValue())).Downscale, 1.f, 8.f);
			}
			return Downscale <= 1.f ? 1 : 0;
		}
		// The first resident mip of the full chain: the cooker writes the last GetStaticMinTextureResidentMipCount() mips inline
		// (its own MinTextureResidentMipCount, at least 7 in the editor) and the run time keeps those resident
		const int32 NumMips = int32(FMath::FloorLog2(uint32(FMath::Max(SizeX, SizeY)))) + 1;
		const int32 ResidentShortSide = FMath::Min(SizeX, SizeY) >> FMath::Max(0, NumMips - UTexture::GetStaticMinTextureResidentMipCount());
		return ResidentShortSide >= 8 ? 1 : (ResidentShortSide >= 4 ? 0 : -1);
#else
		return 0;
#endif
	}

#if WITH_EDITORONLY_DATA
	/**
	 * Whether this texture streams: the cook writes it with streamed mips and the run time streams them, so its GPU texture can
	 * start at any mip down to its first resident mip (WholeBlocks). That needs more than one built mip (TMGS_NoMipmaps builds
	 * one, and so does TMGS_LeaveExistingMips with a one-mip source, as the texture compressor decides it), the cook's decision
	 * to write streamed mips, and a power-of-two built size. The cook's decision is GetTextureIsStreamableOnPlatform
	 * (TextureStreamingBuild.cpp, called by UTexture::SerializeCookedPlatformData), mirrored here because it takes the merged
	 * ITargetPlatform, which these controls do not hold: a platform with texture streaming; a 2D texture, or a 2D array while
	 * r.SupportsTexture2DArrayStreaming is on; and UTexture::IsPossibleToStream's cook branch: not NeverStream, not
	 * TEXTUREGROUP_UI, not its own TMGS_NoMipmaps, and a power-of-two source unless a power-of-two mode resizes it (or a
	 * long-lat cubemap). That branch counts every power-of-two mode as a power of two, a resize to a size that is not one too;
	 * the run time does not stream such a texture (UTexture::IsPossibleToStream refuses cooked data whose size is not a power of
	 * two), hence the built-size test. A virtual texture was decided before this.
	 */
	bool Streams(const UTexture* InTexture, TextureMipGenSettings MipGen, bool bPowerOfTwo) const
	{
		const FTextureSource& Source = InTexture->Source;
		if (!bPowerOfTwo || MipGen == TMGS_NoMipmaps || (MipGen == TMGS_LeaveExistingMips && Source.GetNumMips() == 1))
		{
			return false;
		}
		static const IConsoleVariable* const CVarArrayStreaming = IConsoleManager::Get().FindConsoleVariable(TEXT("r.SupportsTexture2DArrayStreaming"));
		const bool bClassStreams = InTexture->IsA<UTexture2D>() || (InTexture->IsA<UTexture2DArray>() && CVarArrayStreaming && CVarArrayStreaming->GetBool());
		if (!bClassStreams || !this->GetTargetPlatformSettings()->SupportsFeature(ETargetPlatformFeatures::TextureStreaming)
			|| InTexture->NeverStream || InTexture->LODGroup == TEXTUREGROUP_UI || InTexture->MipGenSettings == TMGS_NoMipmaps)
		{
			return false;
		}
		return !Source.IsValid() || (Source.AreAllBlocksPowerOfTwo() && FMath::IsPowerOfTwo(Source.GetVolumeSizeZ()))
			|| InTexture->PowerOfTwoMode != ETexturePowerOfTwoSetting::None || Source.IsLongLatCubemap();
	}
#endif

	/**
	 * TextureFormatASTC's "by size" value (0: 12x12, 1: 10x10, 2: 8x8, 3: 6x6, 4: 4x4) for its default (bHQ 0) or HQ (1) size,
	 * read as that module reads it (CookerSettings, then the -astcqualitybysize[hq]= option, then at most 4). Read on every
	 * call, so each texture's package records the config it depends on
	 */
	static int32 QualityBySize(int32 bHQ)
	{
		int32 Value = bHQ ? 4 : 3;
		GConfig->GetInt(TEXT("/Script/UnrealEd.CookerSettings"), bHQ ? TEXT("DefaultASTCQualityBySizeHQ") : TEXT("DefaultASTCQualityBySize"), Value, GEngineIni);
		return CommandLineQualityBySize(bHQ).Get(int32(FMath::Min<uint32>(uint32(Value), 4u)));
	}

public:
	/**
	 * The -astcqualitybysize= (bHQ 0) or -astcqualitybysizehq= (1) option, parsed as QualityBySize and TextureFormatASTC parse
	 * it (an integer, so an empty value is 0, then at most 4), or unset where the option is not given. The cook artifact
	 * WasmASTCTextureRules stores it through this, so two options that cook alike store the same value
	 */
	static TOptional<int32> CommandLineQualityBySize(int32 bHQ)
	{
		int32 Value = 0;
		if (!FParse::Value(FCommandLine::Get(), bHQ ? TEXT("-astcqualitybysizehq=") : TEXT("-astcqualitybysize="), Value))
		{
			return {};
		}
		return int32(FMath::Min<uint32>(uint32(Value), 4u));
	}

private:

	/** WebGPU takes a compressed texture in whole blocks only: 4x4 and 8x8 only where WholeBlocks says so, other block sizes
	 *  never; any for a virtual texture, which the encoder builds at 4x4 */
	static bool BlockSizeFits(int32 QualityBySizeValue, int32 Fit)
	{
		const int32 Value = int32(FMath::Min<uint32>(uint32(QualityBySizeValue), 4u));
		return Fit == 2 || (Value == 4 && Fit >= 0) || (Value == 2 && Fit == 1);
	}
#endif
};

#undef LOCTEXT_NAMESPACE
