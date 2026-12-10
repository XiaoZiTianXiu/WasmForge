// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Engine/ToonProfile.h"
#include "ToonProfileDefinitions.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureCube.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "Math/Float16.h"
#include "Rendering/BurleyNormalizedSSS.h"
#include "EngineModule.h"
#include "RenderTargetPool.h"
#include "PixelShaderUtils.h"
#include "RenderingThread.h"
#include "Rendering/Texture2DResource.h"
#include "RenderGraphResources.h"
#include "RenderGraphBuilder.h"
#include "SubstrateDefinitions.h"
#include "ShaderCompilerCore.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ToonProfile)

DEFINE_LOG_CATEGORY_STATIC(LogToonProfile, Log, All);

///////////////////////////////////////////////////////////////////////////////////////////////////


static TAutoConsoleVariable<int32> CVarToonProfileResolution(
	TEXT("r.Substrate.ToonProfile.Resolution"),
	64,
	TEXT("The resolution of the toon profile texture.\n"),
	ECVF_RenderThreadSafe
);

#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
static TAutoConsoleVariable<int32> CVarToonProfileForceUpdate(
	TEXT("r.Substrate.ToonProfile.ForceUpdate"),
	0,
	TEXT("0: Only update the toon profile as needed.\n")
	TEXT("1: Force to update the toon profile every frame for debugging.\n"),
	ECVF_Cheat | ECVF_RenderThreadSafe);
#endif

static uint32 GetToonProfileResolution()
{
	return FMath::Max(64, CVarToonProfileResolution.GetValueOnRenderThread());
}

static bool ForceUpdateToonProfile()
{
	static int32 LastToonProfileResolution = 0;
	const int32 NewToonProfileResolution = GetToonProfileResolution();
	if (LastToonProfileResolution != NewToonProfileResolution)
	{
		LastToonProfileResolution = NewToonProfileResolution;
		return true;
	}

#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
	return (CVarToonProfileForceUpdate.GetValueOnAnyThread() == 1);
#else
	return false;
#endif
}

///////////////////////////////////////////////////////////////////////////////////////////////////

class FToonProfileUpdateAtlasTileCS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FToonProfileUpdateAtlasTileCS);
	SHADER_USE_PARAMETER_STRUCT(FToonProfileUpdateAtlasTileCS, FGlobalShader);

	using FPermutationDomain = TShaderPermutationDomain<>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(FIntPoint, ToonProfileTextureResolution)
		SHADER_PARAMETER(uint32, ToonProfileIndex)
		SHADER_PARAMETER(float, DiffuseRampOffsetStrength)
		SHADER_PARAMETER(float, DiffuseRampOffsetSize)
		SHADER_PARAMETER(float, SpecularRampOffsetStrength)
		SHADER_PARAMETER(float, SpecularRampOffsetSize)
		SHADER_PARAMETER(float, ShadowHatchingPatternSize)
		SHADER_PARAMETER(float, ShadowHatchingPatternStrength)
		SHADER_PARAMETER(float, DiffuseIndirectScale)
		SHADER_PARAMETER(float, SpecularIndirectScale)
		SHADER_PARAMETER(float, bDiffuseRampIncludeShadow)
		SHADER_PARAMETER(float, SpecularIndirectRampRepetition)
		SHADER_PARAMETER(float, SpecularIndirectReflectionTextureAdditive)
		SHADER_PARAMETER(FLinearColor, SpecularIndirectReflectionTextureColor)
		SHADER_PARAMETER(uint32, SpecularIndirectReflectionMode)

		SHADER_PARAMETER(float, ToonProfileShadowExtinctionCoefficientInInvCentimeter)

		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray, ToonProfileTexture)

		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, DiffuseRampOffsetTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, DiffuseRampOffsetTextureSampler)

		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, SpecularRampOffsetTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, SpecularRampOffsetTextureSampler)

		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, ShadowHatchingPatternTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, ShadowHatchingPatternTextureSampler)

		SHADER_PARAMETER_RDG_TEXTURE(TextureCube, SpecularIndirectReflectionCubemapTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, SpecularIndirectReflectionCubemapTextureSampler)

		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, SpecularIndirectReflection2DTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, SpecularIndirectReflection2DTextureSampler)

		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer, DiffuseRampBufferSRV)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer, SpecularRampBufferSRV)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer, SpecularIndirectRampBufferSRV)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer, ShadowRampBufferSRV)
	END_SHADER_PARAMETER_STRUCT()

	static int32 GetThreadGroupSize()
	{
		return 8;
	}

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return Substrate::IsToonProfileEnabled();
	}
	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREAD_GROUP_COUNT"), GetThreadGroupSize());
	}
};

IMPLEMENT_GLOBAL_SHADER(FToonProfileUpdateAtlasTileCS, "/Engine/Private/ToonProfile.usf", "ToonProfileUpdateAtlasTileCS", SF_Compute);

///////////////////////////////////////////////////////////////////////////////////////////////////
// FToonProfileTextureManager

struct FToonProfileIdQuery
{
	bool bFound = false;		// default to not found
	uint32 AllocationId = 0;	// default entry
};

// render thread
class FToonProfileTextureManager : public FRenderResource
{
public:
	// constructor
	FToonProfileTextureManager();

	// destructor
	~FToonProfileTextureManager();


	// convenience, can be optimized 
	// @param Profile must not be 0, game thread pointer, do not dereference, only for comparison
	int32 AddOrUpdateProfile(const UToonProfile* InProfile, const FGuid& InGuid, const FToonProfileStruct InSettings);

	// O(n) n is a small number
	// @param InProfile must not be 0, game thread pointer, do not dereference, only for comparison
	// @return AllocationId INDEX_NONE: no allocation, should be deallocated with DeallocateToonProfile()
	int32 AddProfile(const UToonProfile* InProfile, const FGuid& InGuid, const FToonProfileStruct Settings);

	// O(n) to find the element, n is the SSProfile count and usually quite small
	void RemoveProfile(const UToonProfile* InProfile);

	// @param InProfile must not be 0, game thread pointer, do not dereference, only for comparison
	void UpdateProfile(const UToonProfile* InProfile, const FToonProfileStruct InSettings);

	// @param InProfile must not be 0, game thread pointer, do not dereference, only for comparison
	void UpdateProfile(FToonProfileIdQuery ToonProfileIdQuery, const FToonProfileStruct Settings);

	// @param Data receives the visualisation data, useful for debugging and testing.
	void FillUpVisualizationData(ToonProfile::FToonProfileAtlasVisualizationData& Data);

	// @return can be nullptr if there is no ToonProfile
	IPooledRenderTarget* GetAtlasTexture(FRDGBuilder& GraphBuilder, EShaderPlatform ShaderPlatform);
	IPooledRenderTarget* GetAtlasTexture();

	//~ Begin FRenderResource Interface.
	/**
		* Release textures when device is lost/destroyed.
		*/
	virtual void ReleaseRHI() override;

	// @param InProfile must not be 0, game thread pointer, do not dereference, only for comparison
	// @return INDEX_NONE if not found
	FToonProfileIdQuery FindAllocationId(const UToonProfile* InProfile) const;

	uint32 GetToonProfileCountUpdateThisFrame() const { return ToonProfileCountUpdateThisFrame; }
private:

	struct FToonProfileEntry
	{
		FToonProfileStruct Settings;
		const UToonProfile* ProfileGT = nullptr; // Game thread pointer! Do not dereference, only for comparison.
	#if WITH_EDITOR
		FString DebugAssetName; // A copy of the asset name because Profile cannot be accessed from render thread later.
	#endif
		bool bRequestAtlasUpdateOnGPU = true;
		FIntPoint DiffuseRampOffsetTextureCachedResolution = FIntPoint::ZeroValue;
		FIntPoint SpecularRampOffsetTextureCachedResolution = FIntPoint::ZeroValue;
		FIntPoint ShadowHatchingPatternTextureCachedResolution = FIntPoint::ZeroValue;
		FIntPoint SpecularIndirectReflectionCubemapTextureCachedResolution = FIntPoint::ZeroValue;
		FIntPoint SpecularIndirectReflection2DTextureCachedResolution = FIntPoint::ZeroValue;
	};
	TArray<FToonProfileEntry> ToonProfileEntries;
	const FTextureReference* Texture = nullptr;
	uint32 ToonProfileCountUpdateThisFrame = 0;
};

// Global resources - lives on the render thread
TGlobalResource<FToonProfileTextureManager> GToonProfileTextureManager;

// ToonProfile atlas storing several texture profiles or 0 if there is no user
static TRefCountPtr<IPooledRenderTarget> GToonProfileTextureAtlas;

FToonProfileTextureManager::FToonProfileTextureManager()
{
	check(IsInGameThread());

	// add element 0, it is used as default profile
	FToonProfileEntry& Entry = ToonProfileEntries.AddDefaulted_GetRef();
	Entry.Settings = FToonProfileStruct();
	Entry.ProfileGT = nullptr;
#if WITH_EDITOR
	Entry.DebugAssetName = TEXT("DefaultProfile");
#endif
}

FToonProfileTextureManager::~FToonProfileTextureManager()
{
}

int32 FToonProfileTextureManager::AddOrUpdateProfile(const UToonProfile* InProfile, const FGuid& Guid, const FToonProfileStruct InSettings)
{
	check(InProfile);

	FToonProfileIdQuery ToonProfileIdQuery = FindAllocationId(InProfile);
		
	if (ToonProfileIdQuery.bFound)
	{
		UpdateProfile(ToonProfileIdQuery, InSettings);
		return ToonProfileIdQuery.AllocationId;
	}

	return AddProfile(InProfile, Guid, InSettings);
}

int32 FToonProfileTextureManager::AddProfile(const UToonProfile* InProfile, const FGuid& Guid, const FToonProfileStruct InSettings)
{
	check(InProfile);
	check(!FindAllocationId(InProfile).bFound);

	FToonProfileIdQuery ToonProfileIdQuery;
	{
		for (int32 i = 1; i < ToonProfileEntries.Num(); ++i)
		{
			if (ToonProfileEntries[i].ProfileGT == nullptr)
			{
				ToonProfileIdQuery.bFound = true;
				ToonProfileIdQuery.AllocationId = i;

				FToonProfileEntry& Entry= ToonProfileEntries[ToonProfileIdQuery.AllocationId];
				Entry.ProfileGT			= InProfile;
			#if WITH_EDITOR
				Entry.DebugAssetName	= InProfile->GetName();
			#endif
				break;
			}
		}

		if (!ToonProfileIdQuery.bFound)
		{
			ToonProfileIdQuery.bFound = true;
			ToonProfileIdQuery.AllocationId = ToonProfileEntries.Num();

			FToonProfileEntry& Entry= ToonProfileEntries.AddDefaulted_GetRef();
			Entry.ProfileGT			= InProfile;
		#if WITH_EDITOR
			Entry.DebugAssetName	= InProfile->GetName();
		#endif
		}
	}

	UpdateProfile(ToonProfileIdQuery, InSettings);

	return ToonProfileIdQuery.AllocationId;
}

void FToonProfileTextureManager::RemoveProfile(const UToonProfile* InProfile)
{
	FToonProfileIdQuery ToonProfileIdQuery = FindAllocationId(InProfile);

	if (ToonProfileIdQuery.bFound)
	{
		// >0 as 0 is used as default profile which should never be removed
		check(ToonProfileIdQuery.AllocationId > 0);
		check(ToonProfileEntries[ToonProfileIdQuery.AllocationId].ProfileGT == InProfile);

		// make it available for reuse
		ToonProfileEntries[ToonProfileIdQuery.AllocationId].ProfileGT = nullptr;
		ToonProfileEntries[ToonProfileIdQuery.AllocationId].Settings.Invalidate();

		// Re-render the freed slice so it reflects the default (invalidated) settings.
		ToonProfileEntries[ToonProfileIdQuery.AllocationId].bRequestAtlasUpdateOnGPU = true;

	#if WITH_EDITOR
		ToonProfileEntries[ToonProfileIdQuery.AllocationId].DebugAssetName = TEXT("Deleted");
	#endif
	}
}

void FToonProfileTextureManager::UpdateProfile(const UToonProfile* InProfile, const FToonProfileStruct InSettings) 
{ 
	UpdateProfile(FindAllocationId(InProfile), InSettings); 
}

void FToonProfileTextureManager::UpdateProfile(FToonProfileIdQuery ToonProfileIdQuery, const FToonProfileStruct Settings)
{
	check(IsInRenderingThread());

	if (ToonProfileIdQuery.bFound)
	{
		check(ToonProfileIdQuery.AllocationId < uint32(ToonProfileEntries.Num()));
		ToonProfileEntries[ToonProfileIdQuery.AllocationId].Settings = Settings;
		// Only this profile's slice needs to be re-rendered; the atlas itself is kept so the other slices are preserved.
		ToonProfileEntries[ToonProfileIdQuery.AllocationId].bRequestAtlasUpdateOnGPU = true;
	}
}

void FToonProfileTextureManager::FillUpVisualizationData(ToonProfile::FToonProfileAtlasVisualizationData& Data)
{
	Data.ToonProfileEntries.Reserve(ToonProfileEntries.Num());
	
	uint32 SliceIndex = 0;
	for (const FToonProfileEntry& Entry : ToonProfileEntries)
	{
		ToonProfile::FToonProfileAtlasVisualizationData::FToonProfileAtlasEntry& NewEntry = Data.ToonProfileEntries.AddDefaulted_GetRef();

	#if WITH_EDITOR
		NewEntry.AssetName = Entry.DebugAssetName;
	#endif
		NewEntry.SliceIndex = SliceIndex;

		SliceIndex++;
	}
}

IPooledRenderTarget* FToonProfileTextureManager::GetAtlasTexture()
{
	return GToonProfileTextureAtlas;
}

IPooledRenderTarget* FToonProfileTextureManager::GetAtlasTexture(FRDGBuilder& GraphBuilder, EShaderPlatform ShaderPlatform)
{
	if (!Substrate::IsToonProfileEnabled())
	{
		return nullptr;
	}
	ToonProfileCountUpdateThisFrame = 0;

	const uint32 ToonProfileCount = ToonProfileEntries.Num();
	check(ToonProfileCount);

	// Force update if cvars have changed.
	bool bForceUpdate = ForceUpdateToonProfile();

	// A cvar/resolution-format change forces a full rebuild.
	if (bForceUpdate)
	{
		GToonProfileTextureAtlas.SafeRelease();
	}

	// Reallocate the atlas only when it does not have enough slices for all profiles.
	const uint32 CurrentAtlasSliceCount = GToonProfileTextureAtlas ? GToonProfileTextureAtlas->GetDesc().ArraySize : 0u;
	const bool bNeedsAllocation = (GToonProfileTextureAtlas == nullptr) || (CurrentAtlasSliceCount < ToonProfileCount);

	// Parse all profiles: mark a slice for re-render if one of its textures has streamed in (tracked via resolution change), and accumulate whether any slice needs rendering this frame.
	bool bAnyProfileRequestAtlasUpdateOnGPU = bNeedsAllocation;
	for (uint32 LayerIt = 0; LayerIt < ToonProfileCount; ++LayerIt)
	{
		FToonProfileEntry& Entry = ToonProfileEntries[LayerIt];
		const FToonProfileStruct& Data = Entry.Settings;

		auto CheckIfTextureHasStreamedIn = [&](FTextureResource* TextureResource, FIntPoint& CachedResolution)
		{
			const uint32 TextureSizeX = TextureResource ? TextureResource->GetSizeX() : 0u;
			const uint32 TextureSizeY = TextureResource ? TextureResource->GetSizeY() : 0u;
			if (TextureSizeX != CachedResolution.X || TextureSizeY != CachedResolution.Y)
			{
				CachedResolution = FIntPoint(TextureSizeX, TextureSizeY);
				Entry.bRequestAtlasUpdateOnGPU = true; // only this profile's slice is affected
			}
		};

		CheckIfTextureHasStreamedIn(Data.DiffuseRampOffsetTexture					? Data.DiffuseRampOffsetTexture->GetResource()						: nullptr, Entry.DiffuseRampOffsetTextureCachedResolution);
		CheckIfTextureHasStreamedIn(Data.SpecularRampOffsetTexture					? Data.SpecularRampOffsetTexture->GetResource()						: nullptr, Entry.SpecularRampOffsetTextureCachedResolution);
		CheckIfTextureHasStreamedIn(Data.ShadowHatchingPatternTexture				? Data.ShadowHatchingPatternTexture->GetResource()					: nullptr, Entry.ShadowHatchingPatternTextureCachedResolution);
		CheckIfTextureHasStreamedIn(Data.SpecularIndirectReflectionCubemapTexture	? Data.SpecularIndirectReflectionCubemapTexture->GetResource()		: nullptr, Entry.SpecularIndirectReflectionCubemapTextureCachedResolution);
		CheckIfTextureHasStreamedIn(Data.SpecularIndirectReflection2DTexture		? Data.SpecularIndirectReflection2DTexture->GetResource()			: nullptr, Entry.SpecularIndirectReflection2DTextureCachedResolution);

		bAnyProfileRequestAtlasUpdateOnGPU |= Entry.bRequestAtlasUpdateOnGPU;
	}

	if (bAnyProfileRequestAtlasUpdateOnGPU)
	{
		FRHICommandListImmediate& RHICmdList = GraphBuilder.RHICmdList;

		const uint32 ToonProfileResolution = GetToonProfileResolution();

		RDG_EVENT_SCOPE(GraphBuilder, "ToonProfile");

		// See ToonProfileCommon.ush
		const uint32 ResolutionX = ToonProfileResolution;
		const uint32 ResolutionY = TOON_PROFILE_TEXTURES_Y + TOON_PROFILE_TEXTURE_COUNT * ToonProfileResolution; // row for ramps, parameters and textures.

		// 1. Create atlas texture (only when it needs (re)allocation; otherwise keep the existing one so non-dirty slices are preserved)
		const FIntPoint ToonProfileResolution2D = FIntPoint(ToonProfileResolution, ResolutionY);
		const EPixelFormat Format = PF_FloatRGBA;
		if (bNeedsAllocation)
		{
			// FindFreeElement replaces the old (too-small) target because the desc's ArraySize differs, so no explicit SafeRelease is needed.
			FPooledRenderTargetDesc Desc(FPooledRenderTargetDesc::Create2DArrayDesc(ToonProfileResolution2D, Format, FClearValueBinding::None, TexCreate_None, TexCreate_UAV | TexCreate_ShaderResource, false, ToonProfileCount));
			GRenderTargetPool.FindFreeElement(RHICmdList, Desc, GToonProfileTextureAtlas, TEXT("ToonProfileTexture"));
		}
		const auto GlobalShaderMap = GetGlobalShaderMap(ShaderPlatform);
		FRDGTextureRef ToonProfileTexture = GraphBuilder.RegisterExternalTexture(GToonProfileTextureAtlas, TEXT("ToonProfileTexture"));
		
		// 2. Optionally clear profiles texture
		if (bForceUpdate)
		{
			AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(ToonProfileTexture), 0.f);
		}

		// 3. Fill in profiles
		FRDGTextureUAVRef ToonProfileUAVSkipBarrier = GraphBuilder.CreateUAV(ToonProfileTexture, ERDGUnorderedAccessViewFlags::SkipBarrier);
		for (uint32 LayerIt = 0; LayerIt < ToonProfileCount; ++LayerIt)
		{
			FToonProfileEntry& Entry = ToonProfileEntries[LayerIt];

			// On a partial update, only re-render slices that are pending; leave the others' data untouched.
			const bool bRenderThisProfile = bNeedsAllocation || Entry.bRequestAtlasUpdateOnGPU;
			if (!bRenderThisProfile)
			{
				continue;
			}

			const FToonProfileStruct& Data = Entry.Settings;

			FTextureResource* DiffuseRampOffsetTextureResource = Data.DiffuseRampOffsetTexture ? Data.DiffuseRampOffsetTexture->GetResource() : nullptr;
			FRHITexture* DiffuseRampOffsetTexture2DRHI = nullptr;
			if (DiffuseRampOffsetTextureResource)
			{
				DiffuseRampOffsetTexture2DRHI = DiffuseRampOffsetTextureResource->GetTexture2DRHI();
			}
			bool bHasDiffuseRampOffsetTexture = DiffuseRampOffsetTexture2DRHI != nullptr;
			DiffuseRampOffsetTexture2DRHI = DiffuseRampOffsetTexture2DRHI ? DiffuseRampOffsetTexture2DRHI : GBlackTexture->TextureRHI->GetTexture2D();

			FTextureResource* SpecularRampOffsetTextureResource = Data.SpecularRampOffsetTexture ? Data.SpecularRampOffsetTexture->GetResource() : nullptr;
			FRHITexture* SpecularRampOffsetTexture2DRHI = nullptr;
			if (SpecularRampOffsetTextureResource)
			{
				SpecularRampOffsetTexture2DRHI = SpecularRampOffsetTextureResource->GetTexture2DRHI();
			}
			bool bHasSpecularRampOffsetTexture = SpecularRampOffsetTexture2DRHI != nullptr;
			SpecularRampOffsetTexture2DRHI = SpecularRampOffsetTexture2DRHI ? SpecularRampOffsetTexture2DRHI : GBlackTexture->TextureRHI->GetTexture2D();

			FTextureResource* ShadowHatchingPatternTextureResource = Data.ShadowHatchingPatternTexture ? Data.ShadowHatchingPatternTexture->GetResource() : nullptr;
			FRHITexture* ShadowHatchingPatternTexture2DRHI = nullptr;
			if (ShadowHatchingPatternTextureResource)
			{
				ShadowHatchingPatternTexture2DRHI = ShadowHatchingPatternTextureResource->GetTexture2DRHI();
			}
			bool bHasShadowHatchingPatternTexture = ShadowHatchingPatternTexture2DRHI != nullptr;
			ShadowHatchingPatternTexture2DRHI = ShadowHatchingPatternTexture2DRHI ? ShadowHatchingPatternTexture2DRHI : GBlackTexture->TextureRHI->GetTexture2D();

			FTextureResource* SpecularIndirectReflectionCubemapTextureResource = Data.SpecularIndirectReflectionCubemapTexture ? Data.SpecularIndirectReflectionCubemapTexture->GetResource() : nullptr;
			FRHITexture* SpecularIndirectReflectionCubemapTextureRHI = nullptr;
			if (SpecularIndirectReflectionCubemapTextureResource)
			{
				SpecularIndirectReflectionCubemapTextureRHI = SpecularIndirectReflectionCubemapTextureResource->GetTextureRHI();
			}
			bool bHasSpecularIndirectReflectionCubemapTexture = SpecularIndirectReflectionCubemapTextureRHI != nullptr;
			SpecularIndirectReflectionCubemapTextureRHI = SpecularIndirectReflectionCubemapTextureRHI ? SpecularIndirectReflectionCubemapTextureRHI : GWhiteTextureCube->TextureRHI->GetTextureCube();

			// Cube texture is prioritised over 2D.
			FTextureResource* SpecularIndirectReflection2DTextureResource = !bHasSpecularIndirectReflectionCubemapTexture && Data.SpecularIndirectReflection2DTexture ? Data.SpecularIndirectReflection2DTexture->GetResource() : nullptr;
			FRHITexture* SpecularIndirectReflection2DTextureRHI = nullptr;
			if (SpecularIndirectReflection2DTextureResource)
			{
				SpecularIndirectReflection2DTextureRHI = SpecularIndirectReflection2DTextureResource->GetTexture2DRHI();
			}
			bool bHasSpecularIndirectReflection2DTexture = SpecularIndirectReflection2DTextureRHI != nullptr;
			SpecularIndirectReflection2DTextureRHI = SpecularIndirectReflection2DTextureRHI ? SpecularIndirectReflection2DTextureRHI : GWhiteTexture->TextureRHI->GetTexture2D();
			
			FToonProfileUpdateAtlasTileCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FToonProfileUpdateAtlasTileCS::FParameters>();
			PassParameters->ToonProfileTexture = ToonProfileUAVSkipBarrier;
			PassParameters->ToonProfileTextureResolution = ToonProfileTexture->Desc.Extent;
			PassParameters->ToonProfileIndex = LayerIt;
			PassParameters->DiffuseRampOffsetStrength = bHasDiffuseRampOffsetTexture ? Data.DiffuseRampOffsetStrength : 0.0f;
			PassParameters->DiffuseRampOffsetSize = Data.DiffuseRampOffsetSize;
			PassParameters->SpecularRampOffsetStrength = bHasSpecularRampOffsetTexture ? Data.SpecularRampOffsetStrength : 0.0f;
			PassParameters->SpecularRampOffsetSize = Data.SpecularRampOffsetSize;
			PassParameters->ToonProfileShadowExtinctionCoefficientInInvCentimeter = Data.GetShadowExtinctionCoefficientInInvCentimeter();
			PassParameters->ShadowHatchingPatternSize = Data.ShadowHatchingPatternSize;
			PassParameters->ShadowHatchingPatternStrength = bHasShadowHatchingPatternTexture ? Data.ShadowHatchingPatternStrength : 0.0f;

			PassParameters->DiffuseIndirectScale = Data.DiffuseIndirectScale;
			PassParameters->SpecularIndirectScale = Data.SpecularIndirectScale;
			PassParameters->bDiffuseRampIncludeShadow = Data.bDiffuseRampIncludeShadow ? 1.0f : 0.0f;
			PassParameters->SpecularIndirectRampRepetition = Data.SpecularIndirectRampRepetition;

			PassParameters->SpecularIndirectReflectionTextureAdditive = Data.SpecularIndirectReflectionTextureAdditive;
			PassParameters->SpecularIndirectReflectionTextureColor = Data.SpecularIndirectReflectionTextureColor;
			PassParameters->SpecularIndirectReflectionMode = TOON_PROFILE_INDREFLECTION_MODE_DISABLED;
			if(bHasSpecularIndirectReflectionCubemapTexture || bHasSpecularIndirectReflection2DTexture)
			{
				if (bHasSpecularIndirectReflectionCubemapTexture)
				{
					if(Data.SpecularIndirectReflectionCubemapTextureMode == EToonProfileSpecularIndirectReflectionCubemapTextureMode::World)
					{
						PassParameters->SpecularIndirectReflectionMode = TOON_PROFILE_INDREFLECTION_MODE_OCTWORLD;
					}
					else
					{
						PassParameters->SpecularIndirectReflectionMode = TOON_PROFILE_INDREFLECTION_MODE_OCTVIEW;
					}
				}
				else
				{
					PassParameters->SpecularIndirectReflectionMode = TOON_PROFILE_INDREFLECTION_MODE_2DVIEW;
				}
			}

			auto CreateBufferFromColorCurve = [&](const FRuntimeCurveLinearColor& ColorCurve)
			{
					const uint32 ComponentsPerElement = 4;
				const uint32 BytesPerComponent = sizeof(FFloat16);
				const uint32 BytesPerElement = ComponentsPerElement * BytesPerComponent;

				TArray<FFloat16> ColorCurveData;
				ColorCurveData.SetNum(ToonProfileResolution * ComponentsPerElement);
				for (uint32 It = 0; It < ToonProfileResolution; ++It)
				{
					FLinearColor CurveColorSample = ColorCurve.GetLinearColorValue(float(It + 0.5f) / ToonProfileResolution);
					ColorCurveData[It * 4 + 0] = CurveColorSample.R;
					ColorCurveData[It * 4 + 1] = CurveColorSample.G;
					ColorCurveData[It * 4 + 2] = CurveColorSample.B;
					ColorCurveData[It * 4 + 3] = CurveColorSample.A;
				}

				FRDGBufferRef ColorCurveBuffer = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(BytesPerElement, ToonProfileResolution), TEXT("ColorCurveBuffer"), ERDGBufferFlags::MultiFrame);
				GraphBuilder.QueueBufferUpload(ColorCurveBuffer, ColorCurveData.GetData(), BytesPerComponent * ColorCurveData.Num(), ERDGInitialDataFlags::None);

				return ColorCurveBuffer;
			};
			auto CreateBufferFromFloatCurve = [&](const FRuntimeFloatCurve& FloatCurve)
				{
					const uint32 ComponentsPerElement = 4;
					const uint32 BytesPerComponent = sizeof(FFloat16);
					const uint32 BytesPerElement = ComponentsPerElement * BytesPerComponent;

					TArray<FFloat16> ColorCurveData;
					ColorCurveData.SetNum(ToonProfileResolution * ComponentsPerElement);
					for (uint32 It = 0; It < ToonProfileResolution; ++It)
					{
						float CurveSample = FloatCurve.GetRichCurveConst()->Eval(float(It + 0.5f) / ToonProfileResolution);
						ColorCurveData[It * 4 + 0] = CurveSample;
						ColorCurveData[It * 4 + 1] = CurveSample;
						ColorCurveData[It * 4 + 2] = CurveSample;
						ColorCurveData[It * 4 + 3] = CurveSample;
					}

					FRDGBufferRef ColorCurveBuffer = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(BytesPerElement, ToonProfileResolution), TEXT("ColorCurveBuffer"), ERDGBufferFlags::MultiFrame);
					GraphBuilder.QueueBufferUpload(ColorCurveBuffer, ColorCurveData.GetData(), BytesPerComponent * ColorCurveData.Num(), ERDGInitialDataFlags::None);

					return ColorCurveBuffer;
				};

			FRDGBufferRef DiffuseRampBuffer = CreateBufferFromColorCurve(Data.DiffuseRamp);
			PassParameters->DiffuseRampBufferSRV = GraphBuilder.CreateSRV(DiffuseRampBuffer, Format);

			FRDGBufferRef SpecularRampBuffer = CreateBufferFromColorCurve(Data.SpecularRamp);
			PassParameters->SpecularRampBufferSRV = GraphBuilder.CreateSRV(SpecularRampBuffer, Format);

			FRDGBufferRef SpecularIndirectRampBuffer = CreateBufferFromFloatCurve(Data.SpecularIndirectRamp);
			PassParameters->SpecularIndirectRampBufferSRV = GraphBuilder.CreateSRV(SpecularIndirectRampBuffer, Format);

			FRDGBufferRef ShadowRampBuffer = CreateBufferFromFloatCurve(Data.ShadowHatchingPatternDistributionRamp);
			PassParameters->ShadowRampBufferSRV = GraphBuilder.CreateSRV(ShadowRampBuffer, Format);

			// Helper to select SkipTracking or not based on if it's a immutable global render resource. We don't want to let RegisterExternalTexture transition the resource.
			const auto SelectTextureFlag = [](bool bUserTexture)
			{
				return bUserTexture ? ERDGTextureFlags::None : ERDGTextureFlags::SkipTracking;
			};

			PassParameters->DiffuseRampOffsetTexture = GraphBuilder.RegisterExternalTexture(CreateRenderTarget(DiffuseRampOffsetTexture2DRHI, TEXT("DiffuseRampOffsetTexture")), SelectTextureFlag(bHasDiffuseRampOffsetTexture));
			PassParameters->DiffuseRampOffsetTextureSampler = TStaticSamplerState<SF_Trilinear, AM_Wrap, AM_Wrap>::GetRHI();

			PassParameters->SpecularRampOffsetTexture = GraphBuilder.RegisterExternalTexture(CreateRenderTarget(SpecularRampOffsetTexture2DRHI, TEXT("SpecularRampOffsetTexture")), SelectTextureFlag(bHasSpecularRampOffsetTexture));
			PassParameters->SpecularRampOffsetTextureSampler = TStaticSamplerState<SF_Trilinear, AM_Wrap, AM_Wrap>::GetRHI();

			PassParameters->ShadowHatchingPatternTexture = GraphBuilder.RegisterExternalTexture(CreateRenderTarget(ShadowHatchingPatternTexture2DRHI, TEXT("ShadowHatchingPattern")), SelectTextureFlag(bHasShadowHatchingPatternTexture));
			PassParameters->ShadowHatchingPatternTextureSampler = TStaticSamplerState<SF_Trilinear, AM_Wrap, AM_Wrap>::GetRHI();

			PassParameters->SpecularIndirectReflectionCubemapTexture = GraphBuilder.RegisterExternalTexture(CreateRenderTarget(SpecularIndirectReflectionCubemapTextureRHI, TEXT("SpecularIndirectReflectionCubemap")), SelectTextureFlag(bHasSpecularIndirectReflectionCubemapTexture));
			PassParameters->SpecularIndirectReflectionCubemapTextureSampler = TStaticSamplerState<SF_Trilinear, AM_Wrap, AM_Wrap>::GetRHI();

			PassParameters->SpecularIndirectReflection2DTexture = GraphBuilder.RegisterExternalTexture(CreateRenderTarget(SpecularIndirectReflection2DTextureRHI, TEXT("SpecularIndirectReflection2DTexture")), SelectTextureFlag(bHasSpecularIndirectReflection2DTexture));
			PassParameters->SpecularIndirectReflection2DTextureSampler = TStaticSamplerState<SF_Trilinear, AM_Clamp, AM_Clamp>::GetRHI();

			FToonProfileUpdateAtlasTileCS::FPermutationDomain PermutationVector;
			TShaderMapRef<FToonProfileUpdateAtlasTileCS> Shader(GlobalShaderMap, PermutationVector);
			FComputeShaderUtils::AddPass(GraphBuilder, 
				RDG_EVENT_NAME("ToonProfile::UpdateAtlasTileCS"), 
				Shader, 
				PassParameters, 
				FIntVector(
					FMath::DivideAndRoundUp(PassParameters->ToonProfileTextureResolution.X, FToonProfileUpdateAtlasTileCS::GetThreadGroupSize()), 
					FMath::DivideAndRoundUp(PassParameters->ToonProfileTextureResolution.Y, FToonProfileUpdateAtlasTileCS::GetThreadGroupSize()), 
					1)
			);

			// This profile update request has been processed.
			Entry.bRequestAtlasUpdateOnGPU = false;

			// Account for this frame update count for debug.
			ToonProfileCountUpdateThisFrame++;
		}

		// Transit texture to SRV for letting the non-RDG resource to be bound later by the various passes
		FRDGExternalAccessQueue ExternalAccessQueue;
		ExternalAccessQueue.Add(ToonProfileTexture);
		ExternalAccessQueue.Submit(GraphBuilder);
	}
	return GToonProfileTextureAtlas;
}

void FToonProfileTextureManager::ReleaseRHI()
{
	GToonProfileTextureAtlas.SafeRelease();
}

FToonProfileIdQuery FToonProfileTextureManager::FindAllocationId(const UToonProfile* InProfile) const
{
	FToonProfileIdQuery ToonProfileIdQuery;

	// we start at 1 because [0] is the default profile and always [0].Profile = 0 so we don't need to iterate that one
	for (int32 i = 1; i < ToonProfileEntries.Num(); ++i)
	{
		if (ToonProfileEntries[i].ProfileGT == InProfile)
		{
			ToonProfileIdQuery.bFound = true;
			ToonProfileIdQuery.AllocationId = i;
			return ToonProfileIdQuery;
		}
	}
	return ToonProfileIdQuery;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// FToonProfileStruct

FToonProfileStruct::FToonProfileStruct()
{
	auto AddPointToColorCurve = [](FRuntimeCurveLinearColor& LinearColorCurve, float Time, float Value)
	{
		LinearColorCurve.ColorCurves[0].AddKey(Time, Value);
		LinearColorCurve.ColorCurves[1].AddKey(Time, Value);
		LinearColorCurve.ColorCurves[2].AddKey(Time, Value);
	};
	auto AddPointToFloatCurve = [](FRuntimeFloatCurve& FloatCurve, float Time, float Value)
		{
			FloatCurve.EditorCurveData.AddKey(Time, Value);
		};

	AddPointToColorCurve(DiffuseRamp, 0.00f, 0.00f);
	AddPointToColorCurve(DiffuseRamp, 0.25f, 0.00f);
	AddPointToColorCurve(DiffuseRamp, 0.26f, 0.25f);
	AddPointToColorCurve(DiffuseRamp, 0.50f, 0.25f);
	AddPointToColorCurve(DiffuseRamp, 0.51f, 0.50f);
	AddPointToColorCurve(DiffuseRamp, 0.75f, 0.50f);
	AddPointToColorCurve(DiffuseRamp, 0.76f, 0.75f);
	AddPointToColorCurve(DiffuseRamp, 0.99f, 0.75f);
	AddPointToColorCurve(DiffuseRamp, 1.00f, 1.00f);

	AddPointToColorCurve(SpecularRamp, 0.00f, 0.0f);
	AddPointToColorCurve(SpecularRamp, 0.50f, 0.0f);
	AddPointToColorCurve(SpecularRamp, 0.51f, 1.0f);
	AddPointToColorCurve(SpecularRamp, 1.00f, 1.0f);

	AddPointToFloatCurve(SpecularIndirectRamp, 0.0f, 0.0f);
	AddPointToFloatCurve(SpecularIndirectRamp, 1.0f, 1.0f);

	DiffuseRampOffsetTexture = nullptr;
	DiffuseRampOffsetStrength = 0.0f;	// By default, skip.
	DiffuseRampOffsetSize = 1.0f;

	SpecularRampOffsetTexture = nullptr;
	SpecularRampOffsetStrength = 0.0f;	// By default, skip.
	SpecularRampOffsetSize = 1.0f;

	ShadowExtinctionCoefficient = 10.0f;	// Default extinction coefficients that work well.

	ShadowHatchingPatternTexture = nullptr;
	ShadowHatchingPatternSize = 1.0f;
	ShadowHatchingPatternStrength = 1.0f;

	DiffuseIndirectScale = 1.0f;
	SpecularIndirectScale = 1.0f;
	SpecularIndirectRampRepetition = 0.0f;

	SpecularIndirectReflectionCubemapTexture = nullptr;
	SpecularIndirectReflectionCubemapTextureMode = EToonProfileSpecularIndirectReflectionCubemapTextureMode::World;
	SpecularIndirectReflection2DTexture = nullptr;
	SpecularIndirectReflectionTextureAdditive = 0.0f;
	SpecularIndirectReflectionTextureColor = FLinearColor::White;

	bDiffuseRampIncludeShadow = 0;

	AddPointToFloatCurve(ShadowHatchingPatternDistributionRamp, 0.00, 0.0);
	AddPointToFloatCurve(ShadowHatchingPatternDistributionRamp, 1.00, 1.0);
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// UToonProfile

UToonProfile::UToonProfile(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UToonProfile::BeginDestroy()
{
	UToonProfile* Ref = this;
	ENQUEUE_RENDER_COMMAND(RemoveToonProfile)(
	[Ref](FRHICommandList& RHICmdList)
	{
		GToonProfileTextureManager.RemoveProfile(Ref);
	});

#if WITH_EDITOR
	RemoveCurveDelegateHandle();
#endif

	Super::BeginDestroy();
}

#if WITH_EDITOR

void UToonProfile::RemoveCurveDelegateHandle()
{
	auto RemoveDelegateHandle = [](FCurveBinding& CurveBinding, UCurveBase* Curve)
	{
		if (CurveBinding.OnUpdateCurveDelegateHandle.IsValid())
		{
			if (CurveBinding.Curve.IsValid())
			{
				CurveBinding.Curve->OnUpdateCurve.Remove(CurveBinding.OnUpdateCurveDelegateHandle);
			}
			CurveBinding.Curve = nullptr;
			CurveBinding.OnUpdateCurveDelegateHandle.Reset();
		}
	};

	RemoveDelegateHandle(DiffuseRampCurveBinding,			Settings.DiffuseRamp.ExternalCurve);
	RemoveDelegateHandle(SpecularRampCurveBinding,			Settings.SpecularRamp.ExternalCurve);
	RemoveDelegateHandle(ShadowHatchingRampCurveBinding,	Settings.ShadowHatchingPatternDistributionRamp.ExternalCurve);
	RemoveDelegateHandle(SpecularIndirectRampCurveBinding,	Settings.SpecularIndirectRamp.ExternalCurve);
}

void UToonProfile::UpdateCurveDelegateHandle()
{
	RemoveCurveDelegateHandle();

	auto AddDelegateHandle = [this](FCurveBinding& CurveBinding, UCurveBase* Curve)
	{
		if (Curve)
		{
			CurveBinding.Curve = Curve;
			CurveBinding.OnUpdateCurveDelegateHandle = Curve->OnUpdateCurve.AddWeakLambda(this,
				[this](UCurveBase* Curve, EPropertyChangeType::Type ChangeType)
				{
					const UToonProfile* LocalProfile = this;
					const FToonProfileStruct& LocalSettings = LocalProfile->Settings;
					GetRendererModule().InvalidatePathTracedOutput();
					ENQUEUE_RENDER_COMMAND(UpdateToonProfile)(
					[LocalSettings, LocalProfile](FRHICommandListImmediate& RHICmdList)
					{
						GToonProfileTextureManager.UpdateProfile(LocalProfile, LocalSettings);
					});
				}
			);
		}
	};

	AddDelegateHandle(DiffuseRampCurveBinding,			Settings.DiffuseRamp.ExternalCurve);
	AddDelegateHandle(SpecularRampCurveBinding,			Settings.SpecularRamp.ExternalCurve);
	AddDelegateHandle(ShadowHatchingRampCurveBinding,	Settings.ShadowHatchingPatternDistributionRamp.ExternalCurve);
	AddDelegateHandle(SpecularIndirectRampCurveBinding,	Settings.SpecularIndirectRamp.ExternalCurve);
}

void UToonProfile::PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FToonProfileStruct LocalSettings = this->Settings;
	UToonProfile* LocalProfile = this;
	GetRendererModule().InvalidatePathTracedOutput();

	ENQUEUE_RENDER_COMMAND(UpdateToonProfile)(
	[LocalSettings, LocalProfile](FRHICommandListImmediate& RHICmdList)
	{
		// any changes to the setting require an update of the texture
		GToonProfileTextureManager.UpdateProfile(LocalProfile, LocalSettings);
	});

	// We also need to register events when an external curve is updated.
	if(PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_STRING_CHECKED(UToonProfile, Settings)
		&& PropertyChangedEvent.Property != nullptr
		&& PropertyChangedEvent.Property->GetFName() == GET_MEMBER_NAME_CHECKED(FRuntimeCurveLinearColor, ExternalCurve)) // This check works for FRuntimeCurveLinearColor and FRuntimeFloatCurve since both structure uses the same name.
	{
		UpdateCurveDelegateHandle();
	}
}

bool UToonProfile::CanEditChange(const FProperty* InProperty) const
{
	FString PropertyName = InProperty->GetName();

	if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(FToonProfileStruct, DiffuseRampOffsetStrength)
		|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(FToonProfileStruct, DiffuseRampOffsetSize))
	{
		return Settings.DiffuseRampOffsetTexture != nullptr;
	}
	
	if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(FToonProfileStruct, SpecularRampOffsetStrength)
		|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(FToonProfileStruct, SpecularRampOffsetSize))
	{
		return Settings.SpecularRampOffsetTexture != nullptr;
	}
	
	if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(FToonProfileStruct, ShadowHatchingPatternSize)
		|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(FToonProfileStruct, ShadowHatchingPatternStrength))
	{
		return Settings.ShadowHatchingPatternTexture != nullptr;
	}
	
	if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(FToonProfileStruct, SpecularIndirectRamp)
		|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(FToonProfileStruct, SpecularIndirectRampRepetition)
		|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(FToonProfileStruct, SpecularIndirectReflectionCubemapTextureMode)
		|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(FToonProfileStruct, SpecularIndirectReflectionCubemapTexture)
		|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(FToonProfileStruct, SpecularIndirectReflection2DTexture)
		|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(FToonProfileStruct, SpecularIndirectReflectionTextureAdditive)
		|| PropertyName == GET_MEMBER_NAME_STRING_CHECKED(FToonProfileStruct, SpecularIndirectReflectionTextureColor))
	{
		if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(FToonProfileStruct, SpecularIndirectReflection2DTexture))
		{
			// Cube texture is prioritised over 2D.
			return Settings.SpecularIndirectReflectionCubemapTexture == nullptr;
		}

		if (PropertyName == GET_MEMBER_NAME_STRING_CHECKED(FToonProfileStruct, SpecularIndirectReflectionCubemapTextureMode))
		{
			return Settings.SpecularIndirectReflectionCubemapTexture != nullptr;
		}

		static IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Substrate.Experimental.ToonGIReflection"));
		return CVar && CVar->GetInt() > 0;
	}

	return true;
}
#endif // WITH_EDITOR

void UToonProfile::PostLoad()
{
	Super::PostLoad();

#if WITH_EDITOR
	UpdateCurveDelegateHandle();
#endif
}

void UToonProfile::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);

	// When a Toon Profile asset is duplicated/copied pasted (e.g. from the asset browser), we want the guid to be regenerated.
	Guid = FGuid::NewGuid();

#if WITH_EDITOR
	UpdateCurveDelegateHandle();
#endif
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Public API

namespace ToonProfile
{
	float GetToonProfileId(const UToonProfile* In)
	{
		// No profile specified means we use the default one (constant one)
		int32 AllocationId = 0;
		if (In)
		{
			// can be optimized (cached)
			AllocationId = GToonProfileTextureManager.FindAllocationId(In).AllocationId;
		}
		return AllocationId;
	}
	
	int32 AddOrUpdateProfile(const UToonProfile* InProfile, const FGuid& InGuid, const FToonProfileStruct InSettings)
	{
		return GToonProfileTextureManager.AddOrUpdateProfile(InProfile, InGuid, InSettings);
	}

	FRHITexture* GetToonProfileTextureAtlas()
	{
		return GToonProfileTextureAtlas ? GToonProfileTextureAtlas->GetRHI() : nullptr;
	}

	FRHITexture* GetToonProfileTextureAtlasWithFallback()
	{
		return GToonProfileTextureAtlas ? GToonProfileTextureAtlas->GetRHI() : static_cast<FRHITexture*>(GWhiteTexture->TextureRHI);
	}

	void UpdateToonProfileTextureAtlas(FRDGBuilder& GraphBuilder, EShaderPlatform ShaderPlatform)
	{
		GToonProfileTextureManager.GetAtlasTexture(GraphBuilder, ShaderPlatform);
	}

	FToonProfileAtlasVisualizationData GetToonProfileAtlasVisualizationData()
	{
		FToonProfileAtlasVisualizationData Data;

		Data.ToonProfileAtlasTexture = GToonProfileTextureAtlas;
		Data.ToonProfileCountUpdateThisFrame = GToonProfileTextureManager.GetToonProfileCountUpdateThisFrame();

		GToonProfileTextureManager.FillUpVisualizationData(Data);

		return Data;
	}

} // namespace ToonProfile
