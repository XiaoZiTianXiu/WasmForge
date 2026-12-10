// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

class UWorld;

namespace UE::UnrealConsole
{
	/**
	 * Points the engine's default material config keys at a blank transient material, for the curated boot. Call before
	 * anything creates a material, which resolves the default materials. EnsureRendering restores the configured ones,
	 * which rendering needs.
	 */
	void InstallMockDefaultMaterial();

	/**
	 * Brings rendering up in this process on first call: a real RHI, shader types, global shaders and the render setup
	 * that FEngineLoop::PreInit and UEngine::Init would have done at boot. Console boots without any of it, so a
	 * session that never renders pays nothing. Content loaded before the call skipped its render resources, because
	 * the process could not render yet; they are created here.
	 *
	 * Console boots with -nullrhi, which this overrides (FApp::SetNullRHIRequested), so code that checked
	 * FApp::CanEverRender() during boot keeps its answer. From then on the process counts as able to render, including
	 * later commands: loaded materials cache shaders and meshes create render resources. Shader modules loaded after the
	 * call register late (EnableLateShaderRegistration).
	 * Game thread only. Returns true once rendering is available, including on later calls; on failure OutError is set.
	 * A failure after RHIInit is final for the process, and later calls return the same error.
	 */
	bool EnsureRendering(FString* OutError = nullptr);

	/**
	 * Applies the project's rendering console variables (renderer settings, scalability, the device profile), which
	 * FEngineLoop::PreInit applies at boot. Without them Console renders with engine defaults, and content loaded before
	 * rendering builds its derived data with them too: a mesh cached with ray tracing off has no ray tracing representation.
	 * Called once by Console's boot, before any content loads.
	 */
	void ApplyRenderingSettings();

	/**
	 * Tear down what EnsureRendering created, at the points FEngineLoop::Exit does: ShutdownRenderingBeforeModules once
	 * the rendering thread has stopped and before modules shut down, ShutdownRHI after they have and before the task
	 * graph shuts down. Left to static destruction, the pipeline state cache, the shader symbol exports and the shader
	 * compiling thread outlive the statics they use. Both do nothing if no RHI was created. Called by Console's shutdown.
	 */
	void ShutdownRenderingBeforeModules();
	void ShutdownRHI();

	/** True once EnsureRendering has succeeded. */
	bool IsRenderingAvailable();

	/**
	 * Gives World a renderer scene at the RHI's feature level. Worlds created while the process could not render get a
	 * no-op scene and the default feature level; bring-up replaces it for worlds that exist then, and worlds initialized
	 * afterwards with scenes get theirs when they initialize, so this is for any other world. Call after EnsureRendering.
	 * Game thread only.
	 */
	bool PrepareWorldForRendering(UWorld* World, FString* OutError = nullptr);

	/**
	 * Advances rendering by one frame of DeltaSeconds, doing the rendering part of the engine tick, which Console does not run:
	 * moves the clocks of worlds with a renderer scene that nothing else ticks, applies finished asset builds, ticks streaming,
	 * and renders queued scene captures, including those that capture every frame. Captures created in this session in those
	 * worlds first get what a game view has (UnrealConsole.Rendering.GameViewCaptureDefaults).
	 * Once rendering is up, Console calls it from its idle loop (UnrealConsole.Rendering.Tick). A command that renders several
	 * frames before returning calls it between them. Game thread only.
	 */
	void TickRendering(float DeltaSeconds);
}
