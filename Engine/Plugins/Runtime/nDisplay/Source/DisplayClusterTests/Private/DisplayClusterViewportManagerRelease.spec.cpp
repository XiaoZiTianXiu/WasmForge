// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Render/Viewport/IDisplayClusterViewportConfiguration.h"
#include "Render/Viewport/IDisplayClusterViewportManager.h"
#include "Render/Viewport/RenderFrame/DisplayClusterRenderFrameEnums.h"
#include "UObject/WeakObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FDisplayClusterViewportManagerReleaseSpec, "DisplayCluster.ViewportManager.Release", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterBlueprint* Blueprint = nullptr;
	UWorld* World = nullptr;

END_DEFINE_SPEC(FDisplayClusterViewportManagerReleaseSpec)

void FDisplayClusterViewportManagerReleaseSpec::Define()
{
	AfterEach([this]()
	{
		if (Blueprint)
		{
			DisplayClusterTestUtils::CleanUpAssetAndPackage(Blueprint);
			Blueprint = nullptr;
		}

		if (World)
		{
			DisplayClusterTestUtils::CleanUpWorld(World);
			World = nullptr;
		}
	});

	It("releases a previewed stage's viewport manager during garbage collection after its asset was deleted", [this]()
	{
		Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(2, 1);
		UDisplayClusterConfigurationData* AssetConfig = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
		if (AssetConfig == nullptr || AssetConfig->Cluster == nullptr)
		{
			AddError(TEXT("Couldn't create the test asset"));
			return;
		}

		// Viewports of the test asset have an empty region, which the renderer reports as an error once a stage renders
		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& Node : AssetConfig->Cluster->Nodes)
		{
			for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& Viewport : Node.Value->Viewports)
			{
				Viewport.Value->Region = FDisplayClusterConfigurationRectangle(0, 0, 1920, 1080);
			}
		}

		World = DisplayClusterTestUtils::CreateWorld();
		ADisplayClusterRootActor* const Stage = DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint);
		IDisplayClusterViewportManager* const ViewportManager = Stage ? Stage->GetOrCreateViewportManager() : nullptr;
		if (ViewportManager == nullptr)
		{
			AddError(TEXT("The test stage has no viewport manager"));
			return;
		}

		// The test asset's viewports use the mesh policy without a mesh, which logs an error once the preview configures them
		AddExpectedMessagePlain(TEXT("Couldn't create warp interface"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, -1);

		// What the editor preview does before rendering a node: the configuration now references the stage
		if (!TestTrue(TEXT("The preview configuration was updated"),
			ViewportManager->GetConfiguration().UpdateConfigurationForClusterNode(EDisplayClusterRenderFrameMode::PreviewInScene, World, TEXT("Node_1"))))
		{
			return;
		}

		// Delete the asset first, so its class is gone when garbage collection destroys the stage and releases the
		// viewport manager from BeginDestroy. Loading the class then would assert.
		const TWeakObjectPtr<ADisplayClusterRootActor> WeakStage(Stage);
		DisplayClusterTestUtils::CleanUpAssetAndPackage(Blueprint);
		Blueprint = nullptr;

		DisplayClusterTestUtils::CleanUpWorld(World);
		World = nullptr;

		TestFalse(TEXT("Garbage collection destroyed the stage"), WeakStage.IsValid());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
