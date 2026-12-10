// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/Future.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Tasks/Task.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_EDITOR
#include "Editor/TransBuffer.h"
#endif

#include "ToolsetRegistry/ToolsetRegistry.h"
#include "ToolsetRegistry/UToolsetRegistry.h"
#include "FakeToolset.h"
#include "ToolsetRegistryTestFactory.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

BEGIN_DEFINE_SPEC(FToolCallContextSpec,
	"AIAssistant.ToolsetRegistry.ToolCallContextSpec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	TSharedPtr<UE::ToolsetRegistry::FToolsetRegistry> Registry;
	TSharedPtr<UE::ToolsetRegistry::FFakeToolset> Toolset;

	// Held and completed by each spec: TPromise asserts on destruction if never fulfilled.
	TSharedPtr<TPromise<TValueOrError<FString, FString>>> ToolResult;
END_DEFINE_SPEC(FToolCallContextSpec)

void FToolCallContextSpec::Define()
{
	using namespace UE::ToolsetRegistry;

	BeforeEach([this]()
	{
		Registry = FToolsetRegistryTestFactory::CreateForTesting();
		Toolset = MakeShared<FFakeToolset>(TEXT("Fake"));
		TestTrue(TEXT("the fake toolset registered"), Registry->RegisterToolset(Toolset));
		ToolResult = Toolset->AddFakeToolCall(TEXT("Tool"));
	});

	AfterEach([this]()
	{
		ToolResult->EmplaceValue(MakeValue(FString(TEXT("{}"))));
		ToolResult.Reset();
		Toolset.Reset();
		Registry.Reset();
	});

	Describe(TEXT("A context supplied at dispatch"), [this]()
	{
		It(TEXT("reaches the toolset intact"), [this]()
		{
			// The whole point of threading it rather than parking it on the registry: what the
			// host supplies is what the tool is handed, with nothing in between holding a copy.
			const FToolCancellationSource Source = MakeShared<UE::Tasks::FCancellationToken>();
			TStrongObjectPtr<UTransBuffer> Buffer(
				NewObject<UTransBuffer>(GetTransientPackage()));
			Buffer->Initialize(1 * 1024 * 1024);

			FToolCallContext Context;
			Context.ToolCallId = TEXT("call-1");
			Context.CancellationToken = Source;
			Context.CaptureBuffer = Buffer.Get();

			Registry->ExecuteTool(TEXT("Fake.Tool"), FString(), Context);

			TestEqual(TEXT("The id arrived"), Toolset->LastToolCallContext.ToolCallId,
				FString(TEXT("call-1")));
			if (TestTrue(TEXT("The token arrived"),
				Toolset->LastToolCallContext.CancellationToken.IsValid()))
			{
				TestFalse(TEXT("Not canceled at dispatch"),
					Toolset->LastToolCallContext.CancellationToken->IsCanceled());
				Source->Cancel();
				TestTrue(TEXT("Canceling the host's source is observed through it"),
					Toolset->LastToolCallContext.CancellationToken->IsCanceled());
			}
			TestTrue(TEXT("The capture buffer arrived"),
				Toolset->LastToolCallContext.CaptureBuffer.Get()
					== static_cast<UTransactor*>(Buffer.Get()));
		});

		It(TEXT("is empty when the host supplies none"), [this]()
		{
			// The default. A call nobody tracks must not look identified, stoppable, or watched.
			TFuture<TValueOrError<FString, FString>> ToolCall =
				Registry->ExecuteTool(TEXT("Fake.Tool"), FString());

			TestTrue(TEXT("No id forwarded"),
				Toolset->LastToolCallContext.ToolCallId.IsEmpty());
			TestFalse(TEXT("No token forwarded"),
				Toolset->LastToolCallContext.CancellationToken.IsValid());
			// An empty context is also the state of a toolset dispatch never reached, so the
			// assertion above only means something alongside this.
			ToolResult->EmplaceValue(MakeValue(FString(TEXT("{}"))));
			TestTrue(TEXT("Dispatch reached the toolset"), ToolCall.Get().HasValue());
			// AfterEach completes it again; a second completion on a fulfilled promise would
			// assert, so hand the spec a fresh one to close out.
			ToolResult = Toolset->AddFakeToolCall(TEXT("Tool"));
		});

		It(TEXT("is not retained by the registry between calls"), [this]()
		{
			// The behaviour that replaces the old registry-held hook: the registry is a conduit,
			// not a store. One host's context must not leak into another host's call.
			FToolCallContext FirstContext;
			FirstContext.ToolCallId = TEXT("first-call");
			Registry->ExecuteTool(TEXT("Fake.Tool"), FString(), FirstContext);
			TestEqual(TEXT("The first call arrived"), Toolset->LastToolCallContext.ToolCallId,
				FString(TEXT("first-call")));

			ToolResult->EmplaceValue(MakeValue(FString(TEXT("{}"))));
			ToolResult = Toolset->AddFakeToolCall(TEXT("Tool"));

			Registry->ExecuteTool(TEXT("Fake.Tool"), FString());

			TestTrue(TEXT("The second call inherited no id"),
				Toolset->LastToolCallContext.ToolCallId.IsEmpty());
			TestFalse(TEXT("And no token"),
				Toolset->LastToolCallContext.CancellationToken.IsValid());
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
