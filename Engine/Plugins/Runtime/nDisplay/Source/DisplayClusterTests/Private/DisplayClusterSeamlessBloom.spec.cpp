// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Components/DisplayClusterScreenComponent.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterProjectionStrings.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Render/Viewport/Containers/DisplayClusterViewport_Context.h"
#include "Render/Viewport/Containers/DisplayClusterViewport_Enums.h"
#include "Render/Viewport/Containers/DisplayClusterViewport_RenderSettings.h"
#include "Render/Viewport/IDisplayClusterViewport.h"
#include "Render/Viewport/IDisplayClusterViewportConfiguration.h"
#include "Render/Viewport/IDisplayClusterViewportManager.h"
#include "Render/Viewport/RenderFrame/DisplayClusterRenderFrame.h"
#include "Render/Viewport/RenderFrame/DisplayClusterRenderFrameEnums.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FDisplayClusterSeamlessBloomSpec, "DisplayCluster.ViewportManager.SeamlessBloom", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterBlueprint* Blueprint = nullptr;
	UWorld* World = nullptr;

END_DEFINE_SPEC(FDisplayClusterSeamlessBloomSpec)

void FDisplayClusterSeamlessBloomSpec::Define()
{
	AfterEach([this]()
	{
		if (World)
		{
			DisplayClusterTestUtils::CleanUpWorld(World);
			World = nullptr;
		}

		if (Blueprint)
		{
			DisplayClusterTestUtils::CleanUpAssetAndPackage(Blueprint);
			Blueprint = nullptr;
		}
	});

	It("gives seamless bloom only to viewports that render, so no bloom map is made for a viewport fed by media", [this]()
	{
		Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(1, 2);
		World = DisplayClusterTestUtils::CreateWorld();
		ADisplayClusterRootActor* const Stage = World ? DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint) : nullptr;
		UDisplayClusterConfigurationData* const StageConfig = Stage ? Stage->GetConfigData() : nullptr;
		const UDisplayClusterScreenComponent* const Screen = Stage ? Stage->FindComponentByClass<UDisplayClusterScreenComponent>() : nullptr;
		if (StageConfig == nullptr || StageConfig->Cluster == nullptr || Screen == nullptr)
		{
			AddError(TEXT("Couldn't place a test stage with a screen"));
			return;
		}

		// Both viewports look at the stage's screen from its default ViewPoint, so each has a view and the outer viewports' bloom
		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& Node : StageConfig->Cluster->Nodes)
		{
			if (Node.Value == nullptr)
			{
				continue;
			}

			for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& Viewport : Node.Value->Viewports)
			{
				if (Viewport.Value == nullptr)
				{
					continue;
				}

				Viewport.Value->Region = FDisplayClusterConfigurationRectangle(0, 0, 1920, 1080);
				// Configs that still say "simple" are loaded as this mesh policy on the screen
				Viewport.Value->ProjectionPolicy.Type = DisplayClusterProjectionStrings::projection::Mesh;
				Viewport.Value->ProjectionPolicy.Parameters.Add(DisplayClusterProjectionStrings::cfg::mesh::Component, Screen->GetName());
			}
		}

		StageConfig->StageSettings.BloomSettings.bEnabled = true;

		IDisplayClusterViewportManager* const ViewportManager = Stage->GetOrCreateViewportManager();
		if (ViewportManager == nullptr)
		{
			AddError(TEXT("The test stage has no viewport manager"));
			return;
		}

		if (!TestTrue(TEXT("The preview configuration was updated"),
			ViewportManager->GetConfiguration().UpdateConfigurationForClusterNode(EDisplayClusterRenderFrameMode::PreviewInScene, World, TEXT("Node_0"))))
		{
			return;
		}

		IDisplayClusterViewport* const RenderedViewport = ViewportManager->FindViewport(TEXT("VP_0"));
		IDisplayClusterViewport* const MediaInputViewport = ViewportManager->FindViewport(TEXT("VP_1"));
		if (RenderedViewport == nullptr || MediaInputViewport == nullptr)
		{
			AddError(TEXT("The preview has no viewports VP_0 and VP_1"));
			return;
		}

		// What a cluster node does to a viewport whose image arrives over media: it isn't rendered
		FDisplayClusterViewport_RenderSettings MediaInputSettings = MediaInputViewport->GetRenderSettings();
		MediaInputSettings.AssignMediaStates(EDisplayClusterViewportMediaState::Input);
		MediaInputViewport->SetRenderSettings(MediaInputSettings);

		FDisplayClusterRenderFrame RenderFrame;
		if (!TestTrue(TEXT("The frame was set up"), ViewportManager->BeginNewFrame(nullptr, RenderFrame)))
		{
			return;
		}

		const TArray<FDisplayClusterViewport_Context>& RenderedContexts = RenderedViewport->GetContexts();
		const TArray<FDisplayClusterViewport_Context>& MediaInputContexts = MediaInputViewport->GetContexts();
		if (RenderedContexts.IsEmpty() || MediaInputContexts.IsEmpty())
		{
			AddError(TEXT("A viewport has no context this frame"));
			return;
		}

		const FDisplayClusterViewport_Context& RenderedContext = RenderedContexts[0];
		TestFalse(TEXT("VP_0 renders"), static_cast<bool>(RenderedContext.bDisableRender));
		TestTrue(FString::Printf(TEXT("VP_0 gets seamless bloom (lens scale %f)"), RenderedContext.BloomLensProjectionM00), RenderedContext.BloomLensProjectionM00 > 0.f);

		const FDisplayClusterViewport_Context& MediaInputContext = MediaInputContexts[0];
		TestTrue(TEXT("VP_1, fed by media, doesn't render"), static_cast<bool>(MediaInputContext.bDisableRender));
		TestEqual(TEXT("VP_1 gets no seamless bloom, so no map is made for it"), MediaInputContext.BloomLensProjectionM00, 0.f);
		TestTrue(TEXT("VP_1 reads no bloom map"), MediaInputContext.BloomMapName.IsNone());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
