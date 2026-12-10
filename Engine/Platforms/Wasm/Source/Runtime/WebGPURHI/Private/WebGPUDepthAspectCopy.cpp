// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Depth-stencil aspect copies (WebGPUDepthAspectCopy.h).

#include "WebGPUDepthAspectCopy.h"
#include "WebGPUPipelines.h"
#include "WebGPUStats.h"

namespace UE::WebGPU
{
	namespace
	{
		constexpr uint8 DepthAspectBit = 1;
		constexpr uint8 StencilAspectBit = 2;

		/** The aspects draws asked a copy of, by texture name: a render target made again under the same name (the pools, a
		 *  resize) has its copy from its first pass on. Executor */
		TMap<FName, uint8> GAspectCopiesWantedByName;

		uint32 CopyLayers(const FRHITextureDesc& Desc)
		{
			return Desc.IsTextureArray() ? uint32(Desc.ArraySize) : 1u;
		}

		/** 2D and 2D-array textures with both aspects and one sample: what a texture-to-texture copy of the whole texture covers.
		 *  A target forced writable (bForcedWritableDepth) may also be depth only, in any depth format: a whole-subresource
		 *  texture-to-texture copy takes them all (depth32float, depth24plus, depth16unorm), and the copy's view keeps the format.
		 *  Not copied: multisampled and cube targets. No engine web pass reaches either while forced: scene depth is multisampled
		 *  only with MSAA and forward shading (mobile forward with r.Mobile.AntiAliasing=3, or the desktop tier's forward path,
		 *  which no web config turns on), and the passes that read scene depth there sample the resolved single-sample depth;
		 *  cube depth targets (point-light shadows) are written, never attached read-only. If one is sampled in its own forced
		 *  pass, the stand-in binds and a WEBGPU_DEPTH_SRV warning names the texture once (the list in WebGPUDepthAspectCopy.h) */
		bool CanCopyAspects(FWebGPUTexture* Texture);
	}

	bool CanCopyDepthTarget(FWebGPUTexture* Texture)
	{
		return CanCopyAspects(Texture);
	}

	namespace
	{
		/** CanCopyDepthTarget's test (above) */
		bool CanCopyAspects(FWebGPUTexture* Texture)
		{
			const FRHITextureDesc& Desc = Texture->GetDesc();
			const FWebGPUFormatInfo& Format = WebGPUGetFormat(Desc.Format);
			const bool bCopyable = Format.bStencil || Texture->bForcedWritableDepth;
			return Texture->Texture && !Texture->bIsBackBuffer && Format.bDepth && bCopyable && Desc.NumSamples == 1
				&& !Desc.IsTexture3D() && !Desc.IsTextureCube();
		}

		/** Copies the whole texture (both aspects, every mip) into its copy, made on first use. bBothAspects: the copy is recorded
		 *  as current for both aspects; otherwise only for the sampled one (bDepth), as a pass that writes the other made it.
		 *  bForcedTarget only picks the line logged when the copy is first made (a target attached writable only because read-only
		 *  depth fails) */
		void UpdateAspectCopy(FWebGPUTexture* Texture, bool bDepth, bool bBothAspects, bool bForcedTarget)
		{
			const FRHITextureDesc& Desc = Texture->GetDesc();
			const uint32 Layers = CopyLayers(Desc);
			if (!Texture->AspectCopy)
			{
				WGPUTextureDescriptor CopyDesc = WGPU_TEXTURE_DESCRIPTOR_INIT;
				CopyDesc.label = WebGPUString("DepthAspectCopy");
				CopyDesc.dimension = WGPUTextureDimension_2D;
				CopyDesc.size = { uint32(Desc.Extent.X), uint32(Desc.Extent.Y), Layers };
				CopyDesc.format = Texture->Format;
				CopyDesc.mipLevelCount = Desc.NumMips;
				CopyDesc.sampleCount = 1;
				CopyDesc.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
				Texture->AspectCopy = wgpuDeviceCreateTexture(GWebGPU.Device, &CopyDesc);
				if (bForcedTarget)
				{
					UE_LOGF(LogWebGPU, Display, "WEBGPU_DEPTH_COPY %ls (%ls %dx%d): passes that attach it writable only because read-only depth fails here sample a copy of it",
						*Texture->GetName().ToString(), GPixelFormats[Desc.Format].Name, Desc.Extent.X, Desc.Extent.Y);
				}
				else
				{
					UE_LOGF(LogWebGPU, Display, "WEBGPU_DEPTH_COPY %ls (%ls %dx%d): passes that write its %ls sample a copy of its %ls (usage is tracked for the whole texture)",
						*Texture->GetName().ToString(), GPixelFormats[Desc.Format].Name, Desc.Extent.X, Desc.Extent.Y,
						bDepth ? TEXT("stencil") : TEXT("depth"), bDepth ? TEXT("depth") : TEXT("stencil"));
				}
			}
			// both aspects of the WebGPU format created (WebGPU leaves the stored size of a depth format to the implementation:
			// these are the smallest)
			const uint32 BytesPerTexel = Texture->Format == WGPUTextureFormat_Depth32FloatStencil8 ? 5u
				: Texture->Format == WGPUTextureFormat_Depth16Unorm ? 2u : Texture->Format == WGPUTextureFormat_Stencil8 ? 1u : 4u;
			EnsureEncoder();
			for (uint32 Mip = 0; Mip < uint32(Desc.NumMips); ++Mip)
			{
				// Depth-stencil formats copy whole subresources, both aspects
				WGPUTexelCopyTextureInfo From = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
				From.texture = Texture->Texture;
				From.mipLevel = Mip;
				WGPUTexelCopyTextureInfo To = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
				To.texture = Texture->AspectCopy;
				To.mipLevel = Mip;
				const WGPUExtent3D Extent = { uint32(FMath::Max(Desc.Extent.X >> Mip, 1)), uint32(FMath::Max(Desc.Extent.Y >> Mip, 1)), Layers };
				wgpuCommandEncoderCopyTextureToTexture(Exec().Encoder, &From, &To, &Extent);
				FSubmitStats::Add(EStat::DepthCopyBytes, uint64(Extent.width) * Extent.height * Layers * BytesPerTexel);
			}
			FSubmitStats::Add(EStat::DepthCopies);
			Texture->AspectCopyDepthWrites = (bDepth || bBothAspects) ? Texture->DepthWrites : 0;
			Texture->AspectCopyStencilWrites = (!bDepth || bBothAspects) ? Texture->StencilWrites : 0;
		}

		/** What a forced target's pass needs of its copy, for the pass now being begun: CopyDepthAspectForPass acts on it, and
		 *  ForcedDepthCopyWouldRefresh asks it without acting */
		struct FForcedCopyNeed
		{
			uint8 Asked = 0;        // the aspects draws asked for (by texture and by name), plus depth: recorded as wanted
			bool bBoth = false;     // the pass writes no stencil, so the copy may hold both aspects
			bool bRefresh = false;  // the copy is stale for an aspect the pass wants, and can be made
		};

		FForcedCopyNeed ForcedCopyNeed(FWebGPUTexture* Forced)
		{
			FForcedCopyNeed Need;
			Need.Asked = Forced->AspectCopiesWanted | DepthAspectBit;
			if (const uint8* ByName = GAspectCopiesWantedByName.Find(Forced->GetName()))
			{
				Need.Asked |= *ByName;
			}
			// A pass that also writes stencil leaves only the depth in the copy current (its stencil draws bind the stand-in)
			Need.bBoth = !Forced->bForcedPassWritesStencil;
			uint8 Wanted = Need.Asked;
			if ((GKeptWorkDepth > 0 || GPassMustDraw) && Need.bBoth)
			{
				Wanted |= StencilAspectBit;   // render-once work: its stencil too, as it cannot wait for a draw to ask
			}
			const bool bStale = !Forced->AspectCopy || ((Wanted & DepthAspectBit) && Forced->AspectCopyDepthWrites != Forced->DepthWrites)
				|| (Need.bBoth && (Wanted & StencilAspectBit) && Forced->AspectCopyStencilWrites != Forced->StencilWrites);
			Need.bRefresh = bStale && CanCopyAspects(Forced);
			return Need;
		}
	}

	bool ForcedDepthCopyWouldRefresh(FWebGPUTexture* Texture)
	{
		return ForcedCopyNeed(Texture).bRefresh;
	}

	void NoteDepthStencilWrites(FRHITexture* DepthWritten, FRHITexture* StencilWritten)
	{
		if (DepthWritten)
		{
			++static_cast<FWebGPUTexture*>(DepthWritten)->DepthWrites;
		}
		if (StencilWritten)
		{
			++static_cast<FWebGPUTexture*>(StencilWritten)->StencilWrites;
		}
	}

	void CopyDepthAspectForPass(FRHITexture* DepthWritten, FRHITexture* StencilWritten)
	{
		// A target attached writable only because read-only depth fails here (bForcedWritableDepth): its draws sample the copy of
		// whichever aspect they asked for, on every implementation. The pass writes no depth (and no stencil unless it would have
		// anyway, bForcedPassWritesStencil), so the copy made now stays current through it for those aspects. The depth copy is
		// made whenever the target is stale, without waiting for a draw to ask: a forced pass's draws read the scene depth (that
		// is why it is attached read-only), and work that renders once (captures) never asks twice. At most one copy per depth
		// write of the target, and only where read-only depth fails
		FWebGPUTexture* Forced = static_cast<FWebGPUTexture*>(DepthWritten ? DepthWritten : StencilWritten);
		if (Forced && Forced->bForcedWritableDepth)
		{
			const FForcedCopyNeed Need = ForcedCopyNeed(Forced);
			Forced->AspectCopiesWanted |= Need.Asked;
			if (Need.bRefresh)
			{
				UpdateAspectCopy(Forced, true, Need.bBoth, true);
			}
			return;
		}
		// A pass that writes both aspects samples neither on any implementation (the stand-in binds); one that writes neither
		// conflicts with nothing
		if (GWebGPU.bPerAspectUsage || (DepthWritten != nullptr) == (StencilWritten != nullptr))
		{
			return;
		}
		FWebGPUTexture* Texture = static_cast<FWebGPUTexture*>(DepthWritten ? DepthWritten : StencilWritten);
		const uint8 Sampled = DepthWritten ? StencilAspectBit : DepthAspectBit;
		if (!(Texture->AspectCopiesWanted & Sampled))
		{
			const uint8* ByName = GAspectCopiesWantedByName.Find(Texture->GetName());
			if (!ByName || !(*ByName & Sampled))
			{
				return;
			}
			Texture->AspectCopiesWanted |= *ByName;
		}
		if (!CanCopyAspects(Texture))
		{
			return;
		}
		// The copy holds the sampled aspect as it is now: nothing to do. The aspect this pass writes is counted as written
		// already (NoteDepthStencilWrites when the pass was recorded), so the copy never claims it
		const bool bDepth = Sampled == DepthAspectBit;
		if (Texture->AspectCopy && (bDepth ? Texture->AspectCopyDepthWrites == Texture->DepthWrites : Texture->AspectCopyStencilWrites == Texture->StencilWrites))
		{
			return;
		}
		UpdateAspectCopy(Texture, bDepth, false, false);
	}

	bool DepthAspectCopyView(FWebGPUTexture* Texture, FRHIResource* Bound, const FWebGPUShaderBinding& Binding, bool bStencilView,
		WGPUTextureView& OutView, EWebGPUSampleType& OutType)
	{
		if (!Texture || !Bound || (GWebGPU.bPerAspectUsage && !Texture->bForcedWritableDepth))
		{
			return false;
		}
		const uint8 Sampled = bStencilView ? StencilAspectBit : DepthAspectBit;
		if (!(Texture->AspectCopiesWanted & Sampled))
		{
			Texture->AspectCopiesWanted |= Sampled;
			GAspectCopiesWantedByName.FindOrAdd(Texture->GetName()) |= Sampled;
		}
		if (!Texture->AspectCopy || !CanCopyAspects(Texture)
			|| (bStencilView ? Texture->AspectCopyStencilWrites != Texture->StencilWrites : Texture->AspectCopyDepthWrites != Texture->DepthWrites))
		{
			return false;   // asked for: the next pass that writes the other aspect makes the copy
		}
		const FRHITextureDesc& Desc = Texture->GetDesc();
		const uint32 Layers = CopyLayers(Desc);
		uint32 FirstMip = 0, NumMips = Desc.NumMips, FirstSlice = 0, NumSlices = Layers;
		if (Bound->GetType() == RRT_ShaderResourceView)
		{
			const FRHIViewDesc::FTextureSRV::FViewInfo Info = static_cast<FRHIShaderResourceView*>(Bound)->GetDesc().Texture.SRV.GetViewInfo(Texture);
			FirstMip = Info.MipRange.First;
			NumMips = Info.MipRange.Num;
			FirstSlice = Info.ArrayRange.First;
			NumSlices = Info.ArrayRange.Num;
		}
		FirstMip = FMath::Min<uint32>(FirstMip, Desc.NumMips - 1);
		NumMips = FMath::Clamp<uint32>(NumMips, 1, Desc.NumMips - FirstMip);
		FirstSlice = FMath::Min<uint32>(FirstSlice, Layers - 1);
		NumSlices = FMath::Clamp<uint32>(NumSlices, 1, Layers - FirstSlice);
		WGPUTextureViewDimension Dimension = ViewDimension(Binding.Dimension);
		if (Dimension != WGPUTextureViewDimension_2D && Dimension != WGPUTextureViewDimension_2DArray)
		{
			return false;   // a cube or volume slot: the slot checks before this bind its stand-in
		}
		const uint64 Key = uint64(FirstMip) | (uint64(NumMips) << 8) | (uint64(FirstSlice) << 16) | (uint64(NumSlices) << 32) | (uint64(Dimension) << 48)
			| (uint64(bStencilView) << 56);
		if (WGPUTextureView* Found = Texture->AspectCopyViews.Find(Key))
		{
			OutView = *Found;
		}
		else
		{
			WGPUTextureViewDescriptor ViewDesc = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
			ViewDesc.format = bStencilView ? WGPUTextureFormat_Stencil8
				: (Texture->Format == WGPUTextureFormat_Depth32FloatStencil8 || Texture->Format == WGPUTextureFormat_Depth32Float ? WGPUTextureFormat_Depth32Float
				: Texture->Format == WGPUTextureFormat_Depth16Unorm ? WGPUTextureFormat_Depth16Unorm : WGPUTextureFormat_Depth24Plus);
			ViewDesc.dimension = Dimension;
			ViewDesc.baseMipLevel = FirstMip;
			ViewDesc.mipLevelCount = NumMips;
			ViewDesc.baseArrayLayer = FirstSlice;
			ViewDesc.arrayLayerCount = Dimension == WGPUTextureViewDimension_2D ? 1 : NumSlices;
			ViewDesc.aspect = bStencilView ? WGPUTextureAspect_StencilOnly : WGPUTextureAspect_DepthOnly;
			OutView = wgpuTextureCreateView(Texture->AspectCopy, &ViewDesc);
			Texture->AspectCopyViews.Add(Key, OutView);
		}
		OutType = bStencilView ? EWebGPUSampleType::Uint : Texture->SampleType;
		return true;
	}
}
