// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/GraphDslSession.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

namespace SessionTest
{
	FGraphDslSession MakeSession(const FString& AssetPath, const FString& Scope, const FString& Text)
	{
		FGraphDslSession Session;
		Session.AssetPath = AssetPath;
		Session.Scope = Scope;
		Session.BaselineText = Text;
		Session.RevisionToken = FGraphDslSessionManager::ComputeRevisionToken(Text);
		return Session;
	}
}

BEGIN_DEFINE_SPEC(FGraphDslSessionSpec, "GraphDsl.Session", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslSessionSpec)

void FGraphDslSessionSpec::Define()
{
	Describe(TEXT("SessionManager"), [this]()
	{
		It(TEXT("records and finds a session by asset path and scope"), [this]()
		{
			FGraphDslSessionManager Manager;
			Manager.Record(SessionTest::MakeSession(TEXT("/Game/A"), TEXT(""), TEXT("(bind X (Node))")));
			const FGraphDslSession* Found = Manager.Find(TEXT("/Game/A"), TEXT(""));
			TestNotNull(TEXT("found"), Found);
			TestNull(TEXT("other scope not found"), Manager.Find(TEXT("/Game/A"), TEXT("EventGraph")));
		});

		It(TEXT("keeps a baseline for each domain of one asset and scope"), [this]()
		{
			FGraphDslSessionManager Manager;
			FGraphDslSession FromBlueprint = SessionTest::MakeSession(TEXT("/Game/A"), TEXT(""), TEXT("(event)"));
			FromBlueprint.DomainName = TEXT("blueprint");
			FGraphDslSession FromAnimBlueprint = SessionTest::MakeSession(TEXT("/Game/A"), TEXT(""), TEXT("(animgraph)"));
			FromAnimBlueprint.DomainName = TEXT("animblueprint");
			Manager.Record(FromBlueprint);
			Manager.Record(FromAnimBlueprint);

			const FGraphDslSession* FoundBlueprint = Manager.Find(TEXT("/Game/A"), TEXT(""), TEXT("blueprint"));
			const FGraphDslSession* FoundAnimBlueprint = Manager.Find(TEXT("/Game/A"), TEXT(""), TEXT("animblueprint"));
			if (TestNotNull(TEXT("the first domain's baseline"), FoundBlueprint) && TestNotNull(TEXT("the second domain's baseline"), FoundAnimBlueprint))
			{
				TestEqual(TEXT("recording the second did not replace the first"), FoundBlueprint->BaselineText, FString(TEXT("(event)")));
				TestEqual(TEXT("and it holds its own text"), FoundAnimBlueprint->BaselineText, FString(TEXT("(animgraph)")));
			}
			TestNull(TEXT("a domain that read nothing finds nothing"), Manager.Find(TEXT("/Game/A"), TEXT(""), TEXT("other")));
			TestNull(TEXT("and so does a read without a domain"), Manager.Find(TEXT("/Game/A"), TEXT("")));

			Manager.InvalidateAsset(TEXT("/Game/A"));
			TestNull(TEXT("a write to the asset ends the first domain's baseline"), Manager.Find(TEXT("/Game/A"), TEXT(""), TEXT("blueprint")));
			TestNull(TEXT("and the second's"), Manager.Find(TEXT("/Game/A"), TEXT(""), TEXT("animblueprint")));
		});

		It(TEXT("removes the session of one domain and leaves the other"), [this]()
		{
			FGraphDslSessionManager Manager;
			FGraphDslSession FromBlueprint = SessionTest::MakeSession(TEXT("/Game/A"), TEXT(""), TEXT("(event)"));
			FromBlueprint.DomainName = TEXT("blueprint");
			FGraphDslSession FromAnimBlueprint = SessionTest::MakeSession(TEXT("/Game/A"), TEXT(""), TEXT("(animgraph)"));
			FromAnimBlueprint.DomainName = TEXT("animblueprint");
			Manager.Record(FromBlueprint);
			Manager.Record(FromAnimBlueprint);

			Manager.Remove(TEXT("/Game/A"), TEXT(""), TEXT("blueprint"));

			TestNull(TEXT("the removed domain finds nothing"), Manager.Find(TEXT("/Game/A"), TEXT(""), TEXT("blueprint")));
			TestNotNull(TEXT("the other domain keeps its baseline"), Manager.Find(TEXT("/Game/A"), TEXT(""), TEXT("animblueprint")));
		});

		It(TEXT("keeps sessions apart when their names run together"), [this]()
		{
			FGraphDslSessionManager Manager;
			FGraphDslSession Split = SessionTest::MakeSession(TEXT("/Game/A"), TEXT("animX"), TEXT("(one)"));
			Split.DomainName = TEXT("blueprint");
			FGraphDslSession Joined = SessionTest::MakeSession(TEXT("/Game/A"), TEXT("X"), TEXT("(two)"));
			Joined.DomainName = TEXT("blueprintanim");
			Manager.Record(Split);
			Manager.Record(Joined);
			Manager.Record(SessionTest::MakeSession(TEXT("/Game/AB"), TEXT(""), TEXT("(three)")));

			const FGraphDslSession* FoundSplit = Manager.Find(TEXT("/Game/A"), TEXT("animX"), TEXT("blueprint"));
			const FGraphDslSession* FoundJoined = Manager.Find(TEXT("/Game/A"), TEXT("X"), TEXT("blueprintanim"));
			if (TestNotNull(TEXT("the first session"), FoundSplit) && TestNotNull(TEXT("the second session"), FoundJoined))
			{
				TestEqual(TEXT("the first keeps its text"), FoundSplit->BaselineText, FString(TEXT("(one)")));
				TestEqual(TEXT("the second keeps its text"), FoundJoined->BaselineText, FString(TEXT("(two)")));
			}

			Manager.InvalidateAsset(TEXT("/Game/A"));
			TestNull(TEXT("the asset's sessions are gone"), Manager.Find(TEXT("/Game/A"), TEXT("X"), TEXT("blueprintanim")));
			TestNotNull(TEXT("an asset whose path starts the same way is untouched"), Manager.Find(TEXT("/Game/AB"), TEXT("")));
		});

		/** The service decides whether a session is missing or stale; the manager only stores
		 * sessions and computes revision tokens. */
		It(TEXT("InvalidateAsset kills every scope of the asset"), [this]()
		{
			FGraphDslSessionManager Manager;
			Manager.Record(SessionTest::MakeSession(TEXT("/Game/A"), TEXT(""), TEXT("(a)")));
			Manager.Record(SessionTest::MakeSession(TEXT("/Game/A"), TEXT("EventGraph"), TEXT("(b)")));
			Manager.Record(SessionTest::MakeSession(TEXT("/Game/B"), TEXT(""), TEXT("(c)")));

			Manager.InvalidateAsset(TEXT("/Game/A"));

			TestNull(TEXT("A empty scope gone"), Manager.Find(TEXT("/Game/A"), TEXT("")));
			TestNull(TEXT("A event scope gone"), Manager.Find(TEXT("/Game/A"), TEXT("EventGraph")));
			TestNotNull(TEXT("B survives"), Manager.Find(TEXT("/Game/B"), TEXT("")));
		});

		It(TEXT("revision token is a stable short hex prefix"), [this]()
		{
			const FString Token = FGraphDslSessionManager::ComputeRevisionToken(TEXT("hello"));
			TestEqual(TEXT("length"), Token.Len(), 10);
			TestEqual(TEXT("stable"), Token, FGraphDslSessionManager::ComputeRevisionToken(TEXT("hello")));
			TestNotEqual(TEXT("differs for other text"), Token, FGraphDslSessionManager::ComputeRevisionToken(TEXT("world")));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
