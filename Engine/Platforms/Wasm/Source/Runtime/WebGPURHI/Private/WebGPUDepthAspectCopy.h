// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Depth-stencil aspect copies, for implementations that track texture usage for the whole texture (GWebGPU.bPerAspectUsage
// false): there a pass that writes one aspect of a depth-stencil target may not sample the other aspect of that texture (a
// DepthRead_StencilWrite pass that reads SceneDepth: fog, shadow projection). A draw there samples a copy of the texture made
// before the pass instead. The copy is made only for textures whose draws asked for it, and refreshed only when the sampled
// aspect was written since.
//
// The copy has a second user, on every implementation: a depth target attached writable only because read-only depth fails
// (GWebGPU.bWritableDepthAttachments; the texture's bForcedWritableDepth, set by every RHI pass that attaches it as depth and
// read only while that pass is open). Its draws sample the copy of whichever aspect they asked for. The pass writes no depth;
// it writes stencil only when it is DepthRead_StencilWrite (bForcedPassWritesStencil), and those writes still count, so then
// only the depth in the copy is current. The depth copy is made at every forced pass's begin when it is stale (at most one
// copy per depth write); the stencil copy once a draw has asked for it, or in kept-work scopes and passes whose draws must
// not be skipped. RHI passes that continue one WebGPU pass share the copy made at its begin: a forced pass continues the open
// pass only when its own begin would not refresh the copy (ForcedDepthCopyWouldRefresh).
//
// The stand-in binds instead of a copy (WEBGPU_DEPTH_SRV; the one list, which the other comments refer to) when:
// - the copy refuses the target (CanCopyDepthTarget: multisampled or cube; a forced one is named once by a warning);
// - a stencil view is sampled in a pass that writes stencil (the copy's stencil is not current there);
// - an aspect is sampled that no draw had asked for yet (the first such pass; the copy is made from the next one on).

#pragma once

#include "WebGPUContext.h"
#include "WebGPUShaderCode.h"

namespace UE::WebGPU
{
	/** Whether a copy of this depth target can be made (not for multisampled and cube targets). Executor */
	bool CanCopyDepthTarget(FWebGPUTexture* Texture);

	/** A pass or a copy writes these aspects of a depth-stencil texture: copies of them made before are stale. Executor */
	void NoteDepthStencilWrites(FRHITexture* DepthWritten, FRHITexture* StencilWritten);

	/** Before a pass begins (no pass open on the encoder): brings the depth target's copy up to date for the pass's draws. For a
	 *  target attached writable only because read-only depth fails (bForcedWritableDepth): its depth whenever stale; its
	 *  stencil once a draw asked or in kept-work and must-draw passes, and not in a pass that writes stencil. Otherwise, where
	 *  usage is tracked for the whole texture: when the pass writes one aspect and draws asked for the other. Targets the copy
	 *  refuses get none (the file comment's list). Executor */
	void CopyDepthAspectForPass(FRHITexture* DepthWritten, FRHITexture* StencilWritten);

	/** For a target forced writable whose RHI pass is being begun: whether CopyDepthAspectForPass would refresh its copy for that
	 *  pass now (the same test, without acting). Such a pass continues an open pass only when this is false, so the copy the
	 *  open pass's chain samples is the one the pass alone would have made. Executor */
	bool ForcedDepthCopyWouldRefresh(FWebGPUTexture* Texture);

	/** The view of the copy of the aspect a binding samples (the stencil aspect for a stencil-plane view), when the copy holds
	 *  that aspect as it is now (both users: the whole-texture aspect copy and a forced target's copy). Otherwise false, and
	 *  the stand-in binds for that draw: the cases are the file comment's list. Executor */
	bool DepthAspectCopyView(FWebGPUTexture* Texture, FRHIResource* Bound, const FWebGPUShaderBinding& Binding, bool bStencilView,
		WGPUTextureView& OutView, EWebGPUSampleType& OutType);
}
