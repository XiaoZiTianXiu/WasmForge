// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterMoviePipelineSettings.h"
#include "DisplayClusterRootActor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Graph/Nodes/DisplayClusterMovieGraphDeferredPassNode.h"
#include "Graph/Nodes/DisplayClusterMovieGraphPathTracerPassNode.h"
#include "Graph/Nodes/DisplayClusterMovieGraphRenderPassNodeHelper.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

namespace UE::DisplayClusterMoviePipeline::Tests
{
	/** A class path that doesn't resolve, standing in for a stale stored class */
	const TCHAR* const StaleClassPath = TEXT("/Game/DisplayClusterTests/Missing/BP_StaleStage.BP_StaleStage_C");

	/** An actor path in a map that isn't loaded, standing in for rendering another map */
	const TCHAR* const UnloadedActorPath = TEXT("/Game/DisplayClusterTests/Missing/OtherMap.OtherMap:PersistentLevel.Stage");

	/** Calls PostEditChangeProperty as the details panel and Python's set_editor_property(..., notify) do. */
	void NotifyPropertyChanged(UObject& Object, FProperty* Property, FProperty* MemberProperty)
	{
		FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
		Event.MemberProperty = MemberProperty;
		Object.PostEditChangeProperty(Event);
	}
}

BEGIN_DEFINE_SPEC(FDisplayClusterMoviePipelineRootActorClassSpec, "DisplayCluster.Script.RenderTools.MovieRenderQueue", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UWorld* World = nullptr;
	ADisplayClusterRootActor* Stage = nullptr;

	FSoftObjectPath GetStageClassPath() const
	{
		return FSoftObjectPath(Stage ? Stage->GetClass() : nullptr);
	}

	/** The same checks for both Movie Render Graph nDisplay render pass nodes */
	template<typename TRenderPassNode>
	void DefineRenderPassNodeTests(const FString& NodeName);

END_DEFINE_SPEC(FDisplayClusterMoviePipelineRootActorClassSpec)

template<typename TRenderPassNode>
void FDisplayClusterMoviePipelineRootActorClassSpec::DefineRenderPassNodeTests(const FString& NodeName)
{
	using namespace UE::DisplayClusterMoviePipeline::Tests;

	Describe(NodeName, [this]()
	{
		It("syncs RootActorClassRef on a change without a property", [this]()
		{
			TRenderPassNode* Node = NewObject<TRenderPassNode>(GetTransientPackage());
			if (Node == nullptr || Stage == nullptr)
			{
				AddError(TEXT("Failed to create the node or the stage"));
				return;
			}

			// As if a script set the reference without change notifications, then something notified the node
			Node->RootActorRef = Stage;
			NotifyPropertyChanged(*Node, nullptr, nullptr);

			TestEqual(TEXT("RootActorClassRef is the stage's class"), Node->RootActorClassRef.ToSoftObjectPath(), GetStageClassPath());
		});

		It("syncs RootActorClassRef when RootActorRef is set", [this]()
		{
			TRenderPassNode* Node = NewObject<TRenderPassNode>(GetTransientPackage());
			FProperty* RootActorRefProperty = FindFProperty<FProperty>(TRenderPassNode::StaticClass(), GET_MEMBER_NAME_CHECKED(TRenderPassNode, RootActorRef));
			if (Node == nullptr || Stage == nullptr || RootActorRefProperty == nullptr)
			{
				AddError(TEXT("Failed to create the node or the stage, or to find RootActorRef"));
				return;
			}

			Node->RootActorRef = Stage;
			NotifyPropertyChanged(*Node, RootActorRefProperty, RootActorRefProperty);

			TestEqual(TEXT("RootActorClassRef is the stage's class"), Node->RootActorClassRef.ToSoftObjectPath(), GetStageClassPath());
		});

		It("fixes a stale RootActorClassRef (SyncRootActorClass)", [this]()
		{
			TRenderPassNode* Node = NewObject<TRenderPassNode>(GetTransientPackage());
			if (Node == nullptr || Stage == nullptr)
			{
				AddError(TEXT("Failed to create the node or the stage"));
				return;
			}

			Node->RootActorRef = Stage;
			Node->RootActorClassRef = TSoftClassPtr<ADisplayClusterRootActor>(FSoftObjectPath(StaleClassPath));

			TestTrue(TEXT("SyncRootActorClass reports a change"), FDisplayClusterMovieGraphRenderPassNodeHelper::SyncRootActorClass(*Node));
			TestEqual(TEXT("RootActorClassRef is the stage's class"), Node->RootActorClassRef.ToSoftObjectPath(), GetStageClassPath());
			TestFalse(TEXT("A second SyncRootActorClass changes nothing"), FDisplayClusterMovieGraphRenderPassNodeHelper::SyncRootActorClass(*Node));
		});

		It("keeps RootActorClassRef when RootActorRef doesn't resolve", [this]()
		{
			TRenderPassNode* Node = NewObject<TRenderPassNode>(GetTransientPackage());
			if (Node == nullptr)
			{
				AddError(TEXT("Failed to create the node"));
				return;
			}

			Node->RootActorRef = TSoftObjectPtr<ADisplayClusterRootActor>(FSoftObjectPath(UnloadedActorPath));
			Node->RootActorClassRef = TSoftClassPtr<ADisplayClusterRootActor>(FSoftObjectPath(StaleClassPath));

			TestFalse(TEXT("SyncRootActorClass changes nothing"), FDisplayClusterMovieGraphRenderPassNodeHelper::SyncRootActorClass(*Node));
			TestEqual(TEXT("RootActorClassRef is kept"), Node->RootActorClassRef.ToSoftObjectPath(), FSoftObjectPath(StaleClassPath));
		});
	});
}

void FDisplayClusterMoviePipelineRootActorClassSpec::Define()
{
	using namespace UE::DisplayClusterMoviePipeline::Tests;

	BeforeEach([this]()
	{
		World = UWorld::CreateWorld(EWorldType::Game, false, FName(TEXT("DisplayClusterMoviePipelineTestWorld")));
		if (World == nullptr || GEngine == nullptr)
		{
			AddError(TEXT("Failed to create the test world"));
			return;
		}

		World->GetPackage()->SetFlags(RF_Transient | RF_Public);
		World->GetPackage()->AddToRoot();
		GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);

		Stage = World->SpawnActor<ADisplayClusterRootActor>();
		if (Stage == nullptr)
		{
			AddError(TEXT("Failed to spawn the test stage"));
		}
	});

	AfterEach([this]()
	{
		Stage = nullptr;
		if (World)
		{
			UPackage* Package = World->GetPackage();
			if (GEngine)
			{
				GEngine->DestroyWorldContext(World);
			}
			World->DestroyWorld(false);
			World->MarkAsGarbage();
			World = nullptr;

			if (Package)
			{
				Package->RemoveFromRoot();
				Package->MarkAsGarbage();
			}
		}
	});

	Describe("UDisplayClusterMoviePipelineSettings", [this]()
	{
		It("syncs DCRootActorClass when the whole Configuration struct is set", [this]()
		{
			UDisplayClusterMoviePipelineSettings* Settings = NewObject<UDisplayClusterMoviePipelineSettings>(GetTransientPackage());
			FProperty* ConfigurationProperty = FindFProperty<FProperty>(UDisplayClusterMoviePipelineSettings::StaticClass(), GET_MEMBER_NAME_CHECKED(UDisplayClusterMoviePipelineSettings, Configuration));
			if (Settings == nullptr || Stage == nullptr || ConfigurationProperty == nullptr)
			{
				AddError(TEXT("Failed to create the setting or the stage, or to find Configuration"));
				return;
			}

			// What Python's setting.set_editor_property("configuration", conf) does
			FDisplayClusterMoviePipelineConfiguration NewConfiguration = Settings->Configuration;
			NewConfiguration.DCRootActor = Stage;
			Settings->Configuration = NewConfiguration;
			NotifyPropertyChanged(*Settings, ConfigurationProperty, ConfigurationProperty);

			TestEqual(TEXT("DCRootActorClass is the stage's class"), Settings->Configuration.DCRootActorClass.ToSoftObjectPath(), GetStageClassPath());
		});

		It("still syncs and clears DCRootActorClass on a DCRootActor edit", [this]()
		{
			UDisplayClusterMoviePipelineSettings* Settings = NewObject<UDisplayClusterMoviePipelineSettings>(GetTransientPackage());
			FProperty* ConfigurationProperty = FindFProperty<FProperty>(UDisplayClusterMoviePipelineSettings::StaticClass(), GET_MEMBER_NAME_CHECKED(UDisplayClusterMoviePipelineSettings, Configuration));
			FProperty* RootActorProperty = FindFProperty<FProperty>(FDisplayClusterMoviePipelineConfiguration::StaticStruct(), GET_MEMBER_NAME_CHECKED(FDisplayClusterMoviePipelineConfiguration, DCRootActor));
			if (Settings == nullptr || Stage == nullptr || ConfigurationProperty == nullptr || RootActorProperty == nullptr)
			{
				AddError(TEXT("Failed to create the setting or the stage, or to find the properties"));
				return;
			}

			Settings->Configuration.DCRootActor = Stage;
			NotifyPropertyChanged(*Settings, RootActorProperty, ConfigurationProperty);
			TestEqual(TEXT("DCRootActorClass is the stage's class"), Settings->Configuration.DCRootActorClass.ToSoftObjectPath(), GetStageClassPath());

			Settings->Configuration.DCRootActor.Reset();
			NotifyPropertyChanged(*Settings, RootActorProperty, ConfigurationProperty);
			TestTrue(TEXT("Clearing DCRootActor clears DCRootActorClass"), Settings->Configuration.DCRootActorClass.IsNull());
		});

		It("fixes a stale DCRootActorClass (SyncRootActorClass)", [this]()
		{
			UDisplayClusterMoviePipelineSettings* Settings = NewObject<UDisplayClusterMoviePipelineSettings>(GetTransientPackage());
			if (Settings == nullptr || Stage == nullptr)
			{
				AddError(TEXT("Failed to create the setting or the stage"));
				return;
			}

			Settings->Configuration.DCRootActor = Stage;
			Settings->Configuration.DCRootActorClass = TSoftClassPtr<ADisplayClusterRootActor>(FSoftObjectPath(StaleClassPath));

			TestTrue(TEXT("SyncRootActorClass reports a change"), Settings->SyncRootActorClass());
			TestEqual(TEXT("DCRootActorClass is the stage's class"), Settings->Configuration.DCRootActorClass.ToSoftObjectPath(), GetStageClassPath());
			TestFalse(TEXT("A second SyncRootActorClass changes nothing"), Settings->SyncRootActorClass());
		});

		It("keeps DCRootActorClass when DCRootActor doesn't resolve or isn't set", [this]()
		{
			UDisplayClusterMoviePipelineSettings* Settings = NewObject<UDisplayClusterMoviePipelineSettings>(GetTransientPackage());
			FProperty* ConfigurationProperty = FindFProperty<FProperty>(UDisplayClusterMoviePipelineSettings::StaticClass(), GET_MEMBER_NAME_CHECKED(UDisplayClusterMoviePipelineSettings, Configuration));
			if (Settings == nullptr || ConfigurationProperty == nullptr)
			{
				AddError(TEXT("Failed to create the setting or to find Configuration"));
				return;
			}

			const FSoftObjectPath ClassPath(StaleClassPath);
			Settings->Configuration.DCRootActor = TSoftObjectPtr<ADisplayClusterRootActor>(FSoftObjectPath(UnloadedActorPath));
			Settings->Configuration.DCRootActorClass = TSoftClassPtr<ADisplayClusterRootActor>(ClassPath);
			TestFalse(TEXT("SyncRootActorClass changes nothing for an unloaded actor"), Settings->SyncRootActorClass());
			TestEqual(TEXT("DCRootActorClass is kept for an unloaded actor"), Settings->Configuration.DCRootActorClass.ToSoftObjectPath(), ClassPath);

			// A class set alone (e.g. from Python) selects the stage by class; a whole-struct change keeps it
			Settings->Configuration.DCRootActor.Reset();
			NotifyPropertyChanged(*Settings, ConfigurationProperty, ConfigurationProperty);
			TestEqual(TEXT("DCRootActorClass is kept without DCRootActor"), Settings->Configuration.DCRootActorClass.ToSoftObjectPath(), ClassPath);
		});
	});

	DefineRenderPassNodeTests<UDisplayClusterMovieGraphDeferredRenderPassNode>(TEXT("UDisplayClusterMovieGraphDeferredRenderPassNode"));
	DefineRenderPassNodeTests<UDisplayClusterMovieGraphPathTracerRenderPassNode>(TEXT("UDisplayClusterMovieGraphPathTracerRenderPassNode"));
}

#endif
