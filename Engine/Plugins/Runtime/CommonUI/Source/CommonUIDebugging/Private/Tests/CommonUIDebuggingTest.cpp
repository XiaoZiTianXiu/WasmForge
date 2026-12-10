// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#include "CommonActivatableWidget.h"
#include "CommonUIDebuggingTypes.h"
#include "CommonUIEventLogger.h"
#include "CommonUIQuery.h"
#include "CommonUITreeGraphModel.h"
#include "CommonUITreeGraphReader.h"
#include "CommonUITreeVisualizer.h"
#include "CoreGlobals.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/CString.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Guid.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "Widgets/Layout/SBox.h"

namespace CommonUIDebuggingTest
{
	const auto Flags =
		EAutomationTestFlags::EditorContext |
		EAutomationTestFlags::ProductFilter |
		EAutomationTestFlags::CriticalPriority;
}

BEGIN_DEFINE_SPEC(FCommonUIDebuggingSpec, "CommonUI.Debugging", CommonUIDebuggingTest::Flags)

	// Fixture widgets are reachable only from here, so without a strong reference a GC between
	// creating one and asserting on it would collect it.
	TArray<TStrongObjectPtr<UCommonActivatableWidget>> Widgets;

	// Set only for the tests that need the event logger's world filter to accept their fixtures.
	UWorld* FixtureWorld = nullptr;

	/**
	 * A bare activatable widget the event logger accepts as belonging to the inspected world.
	 *
	 * The event logger ignores widgets whose GetWorld() differs from the resolved PIE world.
	 * UCommonUserWidget::GetWorld() falls back to GWorld - the editor world - when the outer chain
	 * yields nothing, so a widget outered to the transient package reports the wrong world rather
	 * than none, and is filtered out. Outering to the fixture world when there is one is what makes
	 * the widget visible to the event logger.
	 */
	UCommonActivatableWidget* MakeWidget(const FString& Name)
	{
		UObject* Outer = FixtureWorld ? (UObject*)FixtureWorld : GetTransientPackage();
		UCommonActivatableWidget* Widget = NewObject<UCommonActivatableWidget>(Outer, FName(*Name));
		Widgets.Add(TStrongObjectPtr<UCommonActivatableWidget>(Widget));
		return Widget;
	}

	/**
	 * Stands up a PIE-typed world that CommonUIQuery::ResolvePIEWorld finds, so the event logger's
	 * world filter can be exercised without launching an actual PIE session.
	 *
	 * Registered with the engine (rather than a bare UWorld::CreateWorld) because resolution walks
	 * GEngine's world contexts looking for the PIE one. The world does not tick and has no game
	 * instance; the event logger tolerates that, and none of these tests need players or routers.
	 */
	void CreateFixtureWorld()
	{
		FixtureWorld = UWorld::CreateWorld(EWorldType::PIE, /*bInformEngineOfWorld=*/false, FName(*UniqueName(TEXT("CommonUIDebuggingFixtureWorld"))));
		FixtureWorld->SetShouldTick(false);
		GEngine->CreateNewWorldContext(EWorldType::PIE).SetCurrentWorld(FixtureWorld);
	}

	void DestroyFixtureWorld()
	{
		if (!FixtureWorld)
		{
			return;
		}

		GEngine->DestroyWorldContext(FixtureWorld);
		FixtureWorld->DestroyWorld(/*bBroadcastWorldDestroyedEvent=*/false);
		FixtureWorld = nullptr;
	}

	// The event logger and the widget iterator see every activatable widget alive in the editor, so
	// assertions have to address this test's own widgets by a name nothing else can collide with.
	static FString UniqueName(const TCHAR* Prefix)
	{
		return FString::Printf(TEXT("%s_%s"), Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	}

	// The no-session error paths cannot be asserted while a session is running.
	static bool IsPIERunning()
	{
		return CommonUIQuery::ResolvePIEGameInstance() != nullptr;
	}

	static const FCommonUIOverlayEntry* FindEntry(const TArray<FCommonUIOverlayEntry>& Entries, const UWidget* Widget)
	{
		return Entries.FindByPredicate([Widget](const FCommonUIOverlayEntry& Entry)
		{
			return Entry.UMGWidget.Get() == Widget;
		});
	}

	/**
	 * The structured tree a snapshot carries, written the way the router reports one: pre-order, every
	 * parent before its children. Add places a node under the last node one level shallower, and a
	 * node at depth zero starts a root, so a tree reads as a sequence of chained calls.
	 */
	struct FTreeSnapshotBuilder
	{
		FCommonUITreeSnapshot Snapshot;

		/** Roots added from here on belong to DomainName; the empty name is the domain-less set. */
		FTreeSnapshotBuilder& Domain(const TCHAR* DomainName)
		{
			PendingDomain = DomainName;
			return *this;
		}

		/** Marks the root added next as the player's active root. */
		FTreeSnapshotBuilder& ActiveRoot()
		{
			bNextRootIsActive = true;
			return *this;
		}

		FTreeSnapshotBuilder& Add(int32 Depth, const TCHAR* Name, bool bActivated = true)
		{
			const int32 Index = Snapshot.TreeNodes.Num();
			FCommonUITreeNodeInfo& Node = Snapshot.TreeNodes.AddDefaulted_GetRef();
			Node.WidgetName = Name;
			Node.ClassName = FString::Printf(TEXT("%s_C"), Name);
			Node.bIsActivated = bActivated;
			Node.bSupportsActivationFocus = true;
			Node.PaintLayer = 0;
			Node.Depth = Depth;
			Node.ParentIndex = Depth > 0 ? LastAtDepth[Depth - 1] : INDEX_NONE;

			if (Depth == 0)
			{
				FCommonUITreeRootInfo& Root = Snapshot.TreeRoots.AddDefaulted_GetRef();
				Root.NodeIndex = Index;
				Root.DomainName = PendingDomain;
				Root.bIsActiveRoot = bNextRootIsActive;
				bNextRootIsActive = false;
			}

			LastAtDepth.SetNum(Depth, EAllowShrinking::No);
			LastAtDepth.Add(Index);
			return *this;
		}

		/** Sets the Slate layer of the node added last. */
		FTreeSnapshotBuilder& Layer(int32 PaintLayer)
		{
			Snapshot.TreeNodes.Last().PaintLayer = PaintLayer;
			return *this;
		}

		/** Opts the node added last out of activation focus. */
		FTreeSnapshotBuilder& NoActivationFocus()
		{
			Snapshot.TreeNodes.Last().bSupportsActivationFocus = false;
			return *this;
		}

		/** Turns the node added last into one that outlived its widget, holding NumBindings bindings. */
		FTreeSnapshotBuilder& Invalid(int32 NumBindings)
		{
			FCommonUITreeNodeInfo& Node = Snapshot.TreeNodes.Last();
			Node.bIsInvalid = true;
			Node.bIsActivated = false;
			Node.bSupportsActivationFocus = false;
			Node.WidgetName.Reset();
			Node.ClassName.Reset();
			Node.PaintLayer = INDEX_NONE;
			Node.NumActionBindings = NumBindings;
			return *this;
		}

		/** Appends one binding to the node added last. */
		FTreeSnapshotBuilder& Binding(const TCHAR* ActionName, const TCHAR* InputMode, bool bDisplayInActionBar)
		{
			FCommonUITreeNodeInfo& Node = Snapshot.TreeNodes.Last();
			FCommonUITreeBindingInfo& Info = Node.Bindings.AddDefaulted_GetRef();
			Info.ActionName = ActionName;
			Info.OwnerWidgetName = Node.WidgetName;
			Info.InputMode = InputMode;
			Info.bDisplayInActionBar = bDisplayInActionBar;
			Node.NumActionBindings = Node.Bindings.Num();
			return *this;
		}

	private:
		/** The last node added at each depth, so the next node one level deeper knows its parent. */
		TArray<int32> LastAtDepth;
		FString PendingDomain;
		bool bNextRootIsActive = false;
	};

	/**
	 * A tree exercising every shape the graph has to carry: an active root, a second root beside it,
	 * nested levels, a node holding bindings, and a node that opts out of activation focus with no
	 * cached Slate widget.
	 */
	static FCommonUITreeSnapshot MakeTwoRootSnapshot()
	{
		FTreeSnapshotBuilder Builder;
		Builder.ActiveRoot().Add(0, TEXT("RootMenu")).Layer(1400);
		Builder.Add(1, TEXT("Screen")).Layer(1401)
			.Binding(TEXT("Back"), TEXT("Menu"), true)
			.Binding(TEXT("Confirm"), TEXT("Menu"), false);
		Builder.Add(2, TEXT("Tab"), false).Layer(1402);
		Builder.Add(0, TEXT("OtherRoot")).Layer(900);
		Builder.Add(1, TEXT("OtherChild")).Layer(901);
		Builder.Add(1, TEXT("Passthrough"), false).Layer(INDEX_NONE).NoActivationFocus();
		return Builder.Snapshot;
	}

	/** A tree wide and deep enough that a naive placement would overlap somewhere. */
	static FCommonUITreeSnapshot MakeWideSnapshot()
	{
		FTreeSnapshotBuilder Builder;
		Builder.ActiveRoot().Add(0, TEXT("WideRoot"));
		for (int32 BranchIndex = 0; BranchIndex < 5; ++BranchIndex)
		{
			Builder.Add(1, *FString::Printf(TEXT("Branch%d"), BranchIndex)).Layer(100 + BranchIndex);

			// Uneven child counts are what make lopsided subtrees, which is where a parent centered on
			// the wrong point starts colliding with its neighbor.
			for (int32 LeafIndex = 0; LeafIndex <= BranchIndex; ++LeafIndex)
			{
				Builder.Add(2, *FString::Printf(TEXT("Leaf%d_%d"), BranchIndex, LeafIndex), false).Layer(INDEX_NONE);
			}
		}
		return Builder.Snapshot;
	}

	static int32 FindNode(const FCommonUITreeGraph& Graph, const TCHAR* Name)
	{
		return Graph.Nodes.IndexOfByPredicate([Name](const FCommonUITreeGraphNode& Node)
		{
			return Node.WidgetName == Name;
		});
	}

	/** FindNode as a pointer, null after a failed TestTrue so a build regression fails the test rather than indexing out of range. */
	const FCommonUITreeGraphNode* FindNodeChecked(const FCommonUITreeGraph& Graph, const TCHAR* Name)
	{
		const int32 Index = FindNode(Graph, Name);
		if (!TestTrue(FString::Printf(TEXT("%s is in the graph"), Name), Index != INDEX_NONE))
		{
			return nullptr;
		}
		return &Graph.Nodes[Index];
	}

	/** MakeTwoRootSnapshot built into a graph and classified against LeafmostName. */
	static FCommonUITreeGraph MakeClassifiedTwoRootGraph(const TCHAR* LeafmostName, const FCommonUITreeGraphFocusInput& Focus = FCommonUITreeGraphFocusInput())
	{
		FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(MakeTwoRootSnapshot());
		CommonUITreeGraph::ClassifyNodes(Graph, LeafmostName, Focus);
		return Graph;
	}

	static const FCommonUITreeGraphVisible::FEntry* FindVisible(const FCommonUITreeGraph& Graph, const FCommonUITreeGraphVisible& Visible, const TCHAR* Name)
	{
		const int32* Slot = Visible.ByIndex.Find(FindNode(Graph, Name));
		return Slot ? &Visible.List[*Slot] : nullptr;
	}

END_DEFINE_SPEC(FCommonUIDebuggingSpec)

void FCommonUIDebuggingSpec::Define()
{
	AfterEach([this]()
	{
		FCommonUIEventLogger::Get().Stop();
		FCommonUIEventLogger::Get().Clear();
		// The widgets are outered to the fixture world, so they go first.
		Widgets.Reset();
		DestroyFixtureWorld();
	});

	Describe(TEXT("UCommonActivatableWidget::OnAnyActivationChanged"), [this]()
	{
		It(TEXT("broadcasts once per committed state change"), [this]()
		{
			UCommonActivatableWidget* Widget = MakeWidget(UniqueName(TEXT("PatchWidget")));

			TArray<bool> Broadcasts;
			const FDelegateHandle Handle = UCommonActivatableWidget::OnAnyActivationChanged.AddLambda(
				[&Broadcasts, Widget](UCommonActivatableWidget& Changed, bool bIsActivated)
				{
					if (&Changed == Widget)
					{
						Broadcasts.Add(bIsActivated);
					}
				});

			Widget->ActivateWidget();
			Widget->ActivateWidget(); // already active: ActivateWidget's guard suppresses a second broadcast
			Widget->DeactivateWidget();
			UCommonActivatableWidget::OnAnyActivationChanged.Remove(Handle);

			if (TestEqual(TEXT("One broadcast per transition"), Broadcasts.Num(), 2))
			{
				TestTrue(TEXT("First broadcast reports activation"), Broadcasts[0]);
				TestFalse(TEXT("Second broadcast reports deactivation"), Broadcasts[1]);
			}
		});

		It(TEXT("reports the widget as already active when it broadcasts activation"), [this]()
		{
			UCommonActivatableWidget* Widget = MakeWidget(UniqueName(TEXT("StateAtBroadcast")));

			bool bWasActiveAtBroadcast = false;
			const FDelegateHandle Handle = UCommonActivatableWidget::OnAnyActivationChanged.AddLambda(
				[&bWasActiveAtBroadcast, Widget](UCommonActivatableWidget& Changed, bool bIsActivated)
				{
					if (&Changed == Widget && bIsActivated)
					{
						bWasActiveAtBroadcast = Changed.IsActivated();
					}
				});

			Widget->ActivateWidget();
			UCommonActivatableWidget::OnAnyActivationChanged.Remove(Handle);

			TestTrue(TEXT("IsActivated() is already true when the delegate fires"), bWasActiveAtBroadcast);
		});
	});

	Describe(TEXT("Shared row formatting"), [this]()
	{
		// The enum, the name table and the filter menu are three separate lists over the same event
		// types. Adding or dropping a type touches all three, and a mismatch is silent: the filter
		// menu would offer a row labelled Unknown, or a name the filter params reject.
		It(TEXT("names and parses every event type the enum declares"), [this]()
		{
			for (int32 TypeIndex = 0; TypeIndex <= (int32)ECommonUIDebuggingEventType::FocusRedirected; ++TypeIndex)
			{
				const ECommonUIDebuggingEventType Type = (ECommonUIDebuggingEventType)TypeIndex;
				const FString Name = CommonUIDebuggingTypes::EventTypeName(Type);
				TestNotEqual(*FString::Printf(TEXT("Type %d has a name"), TypeIndex), Name, FString(TEXT("Unknown")));

				ECommonUIDebuggingEventType Parsed = ECommonUIDebuggingEventType::Activated;
				if (TestTrue(*FString::Printf(TEXT("%s parses back"), *Name), CommonUIDebuggingTypes::ParseEventType(Name, Parsed)))
				{
					TestEqual(*FString::Printf(TEXT("%s round-trips"), *Name), Parsed, Type);
				}
				TestTrue(*FString::Printf(TEXT("%s is offered as a filter value"), *Name),
					CommonUIDebuggingTypes::AllEventTypeNames().Contains(Name));
			}
		});

		// The reason is the only part of a redirect entry that says which CommonUI mechanism moved
		// focus, so an unnamed one would leave the reader unable to tell a desired-focus redirect
		// from a fallback - the distinction the category exists to make.
		It(TEXT("names every focus redirect reason distinctly"), [this]()
		{
			const ECommonUIFocusRedirectReason Reasons[] =
			{
				ECommonUIFocusRedirectReason::AutoRestore,
				ECommonUIFocusRedirectReason::DesiredFocusTarget,
				ECommonUIFocusRedirectReason::LeafmostWidgetFallback,
				ECommonUIFocusRedirectReason::GameViewportFallback,
				ECommonUIFocusRedirectReason::SelfSetFocusAccepted
			};

			TSet<FString> SeenNames;
			for (ECommonUIFocusRedirectReason Reason : Reasons)
			{
				const FString Name = CommonUIQuery::FocusRedirectReasonToString(Reason);
				TestNotEqual(TEXT("Reason has a name"), Name, FString(TEXT("Unknown")));
				TestFalse(*FString::Printf(TEXT("%s is not a duplicate"), *Name), SeenNames.Contains(Name));
				SeenNames.Add(Name);
			}
		});
	});

	Describe(TEXT("Widget addressing"), [this]()
	{
		It(TEXT("resolves an unambiguous substring case-insensitively"), [this]()
		{
			const FString Stem = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			UCommonActivatableWidget* Alpha = MakeWidget(FString::Printf(TEXT("Alpha_%s"), *Stem));
			UCommonActivatableWidget* Beta = MakeWidget(FString::Printf(TEXT("Beta_%s"), *Stem));

			// Deliberately a partial name in the wrong case, so this exercises the substring path.
			const FString Query = FString::Printf(TEXT("alpha_%s"), *Stem.Left(8).ToLower());

			FString Error;
			UCommonActivatableWidget* Found = CommonUIQuery::SelectActivatableWidgetByName(
				{ Alpha, Beta }, Query, INDEX_NONE, ECommonUIActivationRequirement::Any, Error);

			TestSamePtr(TEXT("Resolved the matching widget"), Found, Alpha);
			TestEqual(TEXT("No error raised"), Error, FString());
		});

		It(TEXT("prefers an exact name over the widgets it is a prefix of"), [this]()
		{
			const FString Stem = FString::Printf(TEXT("Prefix_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
			UCommonActivatableWidget* Exact = MakeWidget(Stem);
			UCommonActivatableWidget* Longer = MakeWidget(Stem + TEXT("_Suffix"));

			FString Error;
			UCommonActivatableWidget* Found = CommonUIQuery::SelectActivatableWidgetByName(
				{ Exact, Longer }, Stem, INDEX_NONE, ECommonUIActivationRequirement::Any, Error);

			TestSamePtr(TEXT("The exact match wins"), Found, Exact);
			TestEqual(TEXT("No ambiguity error"), Error, FString());
		});

		It(TEXT("fails with the candidate list when the name is ambiguous"), [this]()
		{
			const FString Stem = FString::Printf(TEXT("Ambiguous_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
			UCommonActivatableWidget* Alpha = MakeWidget(Stem + TEXT("_Alpha"));
			UCommonActivatableWidget* Beta = MakeWidget(Stem + TEXT("_Beta"));

			FString Error;
			UCommonActivatableWidget* Found = CommonUIQuery::SelectActivatableWidgetByName(
				{ Alpha, Beta }, Stem, INDEX_NONE, ECommonUIActivationRequirement::Any, Error);

			TestNull(TEXT("Ambiguous name resolves nothing"), Found);
			TestTrue(TEXT("The error names the ambiguity"), Error.Contains(TEXT("Ambiguous widget name")));
			TestTrue(TEXT("The error lists the first candidate"), Error.Contains(Alpha->GetName()));
			TestTrue(TEXT("The error lists the second candidate"), Error.Contains(Beta->GetName()));
		});

		It(TEXT("fails with the live widgets when nothing matches"), [this]()
		{
			UCommonActivatableWidget* Widget = MakeWidget(UniqueName(TEXT("Unmatched")));

			FString Error;
			UCommonActivatableWidget* Found = CommonUIQuery::SelectActivatableWidgetByName(
				{ Widget }, TEXT("NoWidgetIsNamedThis"), INDEX_NONE, ECommonUIActivationRequirement::Any, Error);

			TestNull(TEXT("Unknown name resolves nothing"), Found);
			TestTrue(TEXT("The error reports no match"), Error.Contains(TEXT("No live activatable widget matching")));
			TestTrue(TEXT("The error lists the live widgets"), Error.Contains(Widget->GetName()));
		});

		It(TEXT("skips widgets that fail the activation requirement"), [this]()
		{
			const FString Name = UniqueName(TEXT("AlreadyActive"));
			UCommonActivatableWidget* Widget = MakeWidget(Name);
			Widget->ActivateWidget();

			FString InactiveError;
			UCommonActivatableWidget* AsInactive = CommonUIQuery::SelectActivatableWidgetByName(
				{ Widget }, Name, INDEX_NONE, ECommonUIActivationRequirement::MustBeInactive, InactiveError);
			TestNull(TEXT("An active widget is not addressable as inactive"), AsInactive);
			TestTrue(TEXT("The error says which state was required"), InactiveError.Contains(TEXT("No live inactive activatable widget")));

			FString ActiveError;
			UCommonActivatableWidget* AsActive = CommonUIQuery::SelectActivatableWidgetByName(
				{ Widget }, Name, INDEX_NONE, ECommonUIActivationRequirement::MustBeActive, ActiveError);
			TestSamePtr(TEXT("An active widget is addressable as active"), AsActive, Widget);
			TestEqual(TEXT("No error raised"), ActiveError, FString());
		});

		It(TEXT("rejects an empty name"), [this]()
		{
			FString Error;
			UCommonActivatableWidget* Found = CommonUIQuery::SelectActivatableWidgetByName(
				{}, TEXT(""), INDEX_NONE, ECommonUIActivationRequirement::Any, Error);

			TestNull(TEXT("An empty name resolves nothing"), Found);
			TestTrue(TEXT("The error explains what to pass"), Error.Contains(TEXT("WidgetName is empty")));
		});

		It(TEXT("names the player scope it searched"), [this]()
		{
			FString Error;
			CommonUIQuery::SelectActivatableWidgetByName(
				{}, TEXT("Anything"), /*LocalPlayerIndex=*/1, ECommonUIActivationRequirement::Any, Error);

			TestTrue(TEXT("The error names the player scope"), Error.Contains(TEXT("for local player 1")));
		});
	});

	Describe(TEXT("ClassifyOverlayEntries"), [this]()
	{
		It(TEXT("ranks the leafmost node above the active root and the active root above plain activations"), [this]()
		{
			UCommonActivatableWidget* Leafmost = MakeWidget(UniqueName(TEXT("Leafmost")));
			UCommonActivatableWidget* ActiveRoot = MakeWidget(UniqueName(TEXT("ActiveRoot")));
			UCommonActivatableWidget* InRoot = MakeWidget(UniqueName(TEXT("InRoot")));
			UCommonActivatableWidget* OutsideRoot = MakeWidget(UniqueName(TEXT("OutsideRoot")));
			for (UCommonActivatableWidget* Widget : { Leafmost, ActiveRoot, InRoot, OutsideRoot })
			{
				Widget->ActivateWidget();
			}

			FCommonUIClassificationInput Input;
			Input.ActiveRootWidgetName = ActiveRoot->GetName();
			Input.Leafmost = Leafmost;
			Input.Widgets = {
				{ Leafmost, /*bIsInActiveRoot=*/true },
				{ ActiveRoot, /*bIsInActiveRoot=*/true },
				{ InRoot, /*bIsInActiveRoot=*/true },
				{ OutsideRoot, /*bIsInActiveRoot=*/false }
			};

			TArray<FCommonUIOverlayEntry> Entries;
			ClassifyOverlayEntries(Input, Entries);

			TestEqual(TEXT("One entry per widget"), Entries.Num(), 4);

			const FCommonUIOverlayEntry* LeafmostEntry = FindEntry(Entries, Leafmost);
			const FCommonUIOverlayEntry* ActiveRootEntry = FindEntry(Entries, ActiveRoot);
			const FCommonUIOverlayEntry* InRootEntry = FindEntry(Entries, InRoot);
			const FCommonUIOverlayEntry* OutsideRootEntry = FindEntry(Entries, OutsideRoot);

			if (TestNotNull(TEXT("Leafmost has an entry"), LeafmostEntry))
			{
				TestEqual(TEXT("Leafmost classified as leafmost"), LeafmostEntry->State, ECommonUIOverlayState::Leafmost);
			}
			if (TestNotNull(TEXT("Active root has an entry"), ActiveRootEntry))
			{
				TestEqual(TEXT("Active root classified as the boundary"), ActiveRootEntry->State, ECommonUIOverlayState::ActiveRootBoundary);
			}
			if (TestNotNull(TEXT("In-root widget has an entry"), InRootEntry))
			{
				TestEqual(TEXT("In-root activation classified as activated"), InRootEntry->State, ECommonUIOverlayState::Activated);
				TestTrue(TEXT("The label names the widget"), InRootEntry->Label.Contains(InRoot->GetName()));
				TestTrue(TEXT("The label names the class"), InRootEntry->Label.Contains(TEXT("CommonActivatableWidget")));
				TestTrue(TEXT("The label names the state"), InRootEntry->Label.Contains(LexToString(ECommonUIOverlayState::Activated)));
			}
			if (TestNotNull(TEXT("Out-of-root widget has an entry"), OutsideRootEntry))
			{
				TestEqual(TEXT("Out-of-root activation classified separately"), OutsideRootEntry->State, ECommonUIOverlayState::ActivatedOutsideActiveRoot);
			}
		});

		It(TEXT("classifies the leafmost node even when it is also the active root"), [this]()
		{
			UCommonActivatableWidget* Widget = MakeWidget(UniqueName(TEXT("LeafmostRoot")));
			Widget->ActivateWidget();

			FCommonUIClassificationInput Input;
			Input.ActiveRootWidgetName = Widget->GetName();
			Input.Leafmost = Widget;
			Input.Widgets = { { Widget, /*bIsInActiveRoot=*/true } };

			TArray<FCommonUIOverlayEntry> Entries;
			ClassifyOverlayEntries(Input, Entries);

			if (TestEqual(TEXT("One entry"), Entries.Num(), 1))
			{
				TestEqual(TEXT("Leafmost outranks the active root boundary"), Entries[0].State, ECommonUIOverlayState::Leafmost);
			}
		});

		It(TEXT("omits deactivated widgets unless they are asked for"), [this]()
		{
			UCommonActivatableWidget* Inactive = MakeWidget(UniqueName(TEXT("Inactive")));

			FCommonUIClassificationInput Input;
			Input.Widgets = { { Inactive, /*bIsInActiveRoot=*/false } };

			TArray<FCommonUIOverlayEntry> Omitted;
			ClassifyOverlayEntries(Input, Omitted);
			TestEqual(TEXT("Deactivated widgets are omitted by default"), Omitted.Num(), 0);

			Input.bIncludeInactive = true;
			TArray<FCommonUIOverlayEntry> Included;
			ClassifyOverlayEntries(Input, Included);
			if (TestEqual(TEXT("Deactivated widgets are included on request"), Included.Num(), 1))
			{
				TestEqual(TEXT("Classified as deactivated"), Included[0].State, ECommonUIOverlayState::Deactivated);
			}
		});

		It(TEXT("emits the desired focus target and the actual Slate focus"), [this]()
		{
			UCommonActivatableWidget* DesiredFocusTarget = MakeWidget(UniqueName(TEXT("DesiredFocus")));
			const TSharedRef<SWidget> FocusedSlateWidget = SNew(SBox);

			FCommonUIClassificationInput Input;
			Input.DesiredFocusTarget = DesiredFocusTarget;
			Input.FocusedSlateWidget = FocusedSlateWidget;

			TArray<FCommonUIOverlayEntry> Entries;
			ClassifyOverlayEntries(Input, Entries);

			if (TestEqual(TEXT("One entry per focus target"), Entries.Num(), 2))
			{
				TestEqual(TEXT("The desired focus target is reported"), Entries[0].State, ECommonUIOverlayState::DesiredFocusTarget);
				TestSamePtr(TEXT("It points at the UMG widget"), Entries[0].UMGWidget.Get(), static_cast<const UWidget*>(DesiredFocusTarget));
				TestEqual(TEXT("The Slate focus is reported"), Entries[1].State, ECommonUIOverlayState::SlateFocus);
				TestTrue(TEXT("It points at the Slate widget"), Entries[1].SlateWidget.Pin() == FocusedSlateWidget);
				TestTrue(TEXT("The label names the Slate widget type"), Entries[1].Label.Contains(TEXT("SBox")));
			}
		});

		It(TEXT("labels the owning player when asked"), [this]()
		{
			UCommonActivatableWidget* Widget = MakeWidget(UniqueName(TEXT("PlayerLabelled")));
			Widget->ActivateWidget();

			FCommonUIClassificationInput Input;
			Input.LocalPlayerIndex = 1;
			Input.bLabelPlayerIndex = true;
			Input.Widgets = { { Widget, /*bIsInActiveRoot=*/true } };

			TArray<FCommonUIOverlayEntry> Entries;
			ClassifyOverlayEntries(Input, Entries);

			if (TestEqual(TEXT("One entry"), Entries.Num(), 1))
			{
				TestTrue(TEXT("The label carries the player suffix"), Entries[0].Label.Contains(TEXT("[P1]")));
			}
		});

		It(TEXT("appends to the entries it is given"), [this]()
		{
			UCommonActivatableWidget* Widget = MakeWidget(UniqueName(TEXT("Appended")));
			Widget->ActivateWidget();

			FCommonUIClassificationInput Input;
			Input.Widgets = { { Widget, /*bIsInActiveRoot=*/true } };

			TArray<FCommonUIOverlayEntry> Entries;
			Entries.AddDefaulted();
			ClassifyOverlayEntries(Input, Entries);

			TestEqual(TEXT("Existing entries are preserved so callers can accumulate across players"), Entries.Num(), 2);
		});

		It(TEXT("skips null widgets"), [this]()
		{
			FCommonUIClassificationInput Input;
			Input.bIncludeInactive = true;
			Input.Widgets = { FCommonUIClassificationWidget() };

			TArray<FCommonUIOverlayEntry> Entries;
			ClassifyOverlayEntries(Input, Entries);

			TestEqual(TEXT("A stale candidate produces no entry"), Entries.Num(), 0);
		});

		It(TEXT("keeps only the leafmost activatable and the focus entries when asked"), [this]()
		{
			UCommonActivatableWidget* Leafmost = MakeWidget(UniqueName(TEXT("Leafmost")));
			UCommonActivatableWidget* ActiveRoot = MakeWidget(UniqueName(TEXT("ActiveRoot")));
			UCommonActivatableWidget* OutsideRoot = MakeWidget(UniqueName(TEXT("OutsideRoot")));
			UCommonActivatableWidget* Inactive = MakeWidget(UniqueName(TEXT("Inactive")));
			for (UCommonActivatableWidget* Widget : { Leafmost, ActiveRoot, OutsideRoot })
			{
				Widget->ActivateWidget();
			}
			const TSharedRef<SWidget> FocusedSlateWidget = SNew(SBox);

			FCommonUIClassificationInput Input;
			Input.bLeafmostOnly = true;
			Input.bIncludeInactive = true;
			Input.ActiveRootWidgetName = ActiveRoot->GetName();
			Input.Leafmost = Leafmost;
			Input.DesiredFocusTarget = Leafmost;
			Input.FocusedSlateWidget = FocusedSlateWidget;
			Input.Widgets = {
				{ ActiveRoot, /*bIsInActiveRoot=*/true },
				{ Leafmost, /*bIsInActiveRoot=*/true },
				{ OutsideRoot, /*bIsInActiveRoot=*/false },
				{ Inactive, /*bIsInActiveRoot=*/false }
			};

			TArray<FCommonUIOverlayEntry> Entries;
			ClassifyOverlayEntries(Input, Entries);

			if (TestEqual(TEXT("The leafmost and both focus entries survive"), Entries.Num(), 3))
			{
				TestEqual(TEXT("The leafmost is first"), Entries[0].State, ECommonUIOverlayState::Leafmost);
				TestSamePtr(TEXT("It is the leafmost widget"), Entries[0].UMGWidget.Get(), static_cast<const UWidget*>(Leafmost));
				TestEqual(TEXT("The desired focus target is kept"), Entries[1].State, ECommonUIOverlayState::DesiredFocusTarget);
				TestEqual(TEXT("The Slate focus is kept"), Entries[2].State, ECommonUIOverlayState::SlateFocus);
			}
			TestNull(TEXT("The active root is hidden"), FindEntry(Entries, ActiveRoot));
			TestNull(TEXT("Out-of-root activations are hidden"), FindEntry(Entries, OutsideRoot));
			TestNull(TEXT("Deactivated widgets are hidden even when asked for"), FindEntry(Entries, Inactive));
		});

		It(TEXT("orders the activatable entries by ascending paint layer"), [this]()
		{
			UCommonActivatableWidget* Top = MakeWidget(UniqueName(TEXT("Top")));
			UCommonActivatableWidget* Middle = MakeWidget(UniqueName(TEXT("Middle")));
			UCommonActivatableWidget* Bottom = MakeWidget(UniqueName(TEXT("Bottom")));
			UCommonActivatableWidget* Unpainted = MakeWidget(UniqueName(TEXT("Unpainted")));
			for (UCommonActivatableWidget* Widget : { Top, Middle, Bottom, Unpainted })
			{
				Widget->ActivateWidget();
			}

			FCommonUIClassificationInput Input;
			Input.DesiredFocusTarget = Top;
			Input.Widgets = {
				{ Top, /*bIsInActiveRoot=*/true, /*PaintLayer=*/1400 },
				{ Bottom, /*bIsInActiveRoot=*/true, /*PaintLayer=*/900 },
				{ Unpainted, /*bIsInActiveRoot=*/true, /*PaintLayer=*/INDEX_NONE },
				{ Middle, /*bIsInActiveRoot=*/true, /*PaintLayer=*/1000 }
			};

			TArray<FCommonUIOverlayEntry> Entries;
			ClassifyOverlayEntries(Input, Entries);

			if (TestEqual(TEXT("One entry per widget plus the focus target"), Entries.Num(), 5))
			{
				TestSamePtr(TEXT("Widgets the router has not painted come first"), Entries[0].UMGWidget.Get(), static_cast<const UWidget*>(Unpainted));
				TestSamePtr(TEXT("Then the lowest layer"), Entries[1].UMGWidget.Get(), static_cast<const UWidget*>(Bottom));
				TestSamePtr(TEXT("Then the middle layer"), Entries[2].UMGWidget.Get(), static_cast<const UWidget*>(Middle));
				TestSamePtr(TEXT("The highest layer is outlined last, so it draws on top"), Entries[3].UMGWidget.Get(), static_cast<const UWidget*>(Top));
				TestEqual(TEXT("Each entry carries its layer"), Entries[3].PaintLayer, 1400);
				TestEqual(TEXT("Focus entries stay after every activatable"), Entries[4].State, ECommonUIOverlayState::DesiredFocusTarget);
			}
		});

		It(TEXT("labels whether each activatable supports activation focus"), [this]()
		{
			UCommonActivatableWidget* Focusable = MakeWidget(UniqueName(TEXT("Focusable")));
			UCommonActivatableWidget* Passthrough = MakeWidget(UniqueName(TEXT("Passthrough")));
			Focusable->ActivateWidget();
			Passthrough->ActivateWidget();

			// The flag is a protected designer property, so the fixture flips it the way the editor would.
			FBoolProperty* SupportsFocusProperty = FindFProperty<FBoolProperty>(UCommonActivatableWidget::StaticClass(), TEXT("bSupportsActivationFocus"));
			if (!TestNotNull(TEXT("bSupportsActivationFocus is reflected"), SupportsFocusProperty))
			{
				return;
			}
			SupportsFocusProperty->SetPropertyValue_InContainer(Passthrough, false);

			FCommonUIClassificationInput Input;
			Input.Widgets = {
				{ Focusable, /*bIsInActiveRoot=*/true },
				{ Passthrough, /*bIsInActiveRoot=*/true }
			};

			TArray<FCommonUIOverlayEntry> Entries;
			ClassifyOverlayEntries(Input, Entries);

			const FCommonUIOverlayEntry* FocusableEntry = FindEntry(Entries, Focusable);
			const FCommonUIOverlayEntry* PassthroughEntry = FindEntry(Entries, Passthrough);
			if (TestNotNull(TEXT("The focusable widget has an entry"), FocusableEntry))
			{
				TestTrue(TEXT("It is flagged as supporting activation focus"), FocusableEntry->bSupportsActivationFocus);
				TestTrue(TEXT("Its label says so"), FocusableEntry->Label.Contains(TEXT("[ActivationFocus]")));
			}
			if (TestNotNull(TEXT("The passthrough widget has an entry"), PassthroughEntry))
			{
				TestFalse(TEXT("It is flagged as opting out"), PassthroughEntry->bSupportsActivationFocus);
				TestTrue(TEXT("Its label says so"), PassthroughEntry->Label.Contains(TEXT("[NoActivationFocus]")));
			}
		});
	});

	Describe(TEXT("PlaceOverlayLabel"), [this]()
	{
		const FVector2f OverlaySize(1920.0f, 1080.0f);
		const FVector2f LabelSize(200.0f, 14.0f);

		It(TEXT("sits above the outline when there is room"), [this, OverlaySize, LabelSize]()
		{
			const FSlateRect Target(100.0f, 500.0f, 400.0f, 600.0f);
			const FSlateRect Placed = PlaceOverlayLabel(Target, LabelSize, OverlaySize, {});

			TestTrue(TEXT("The label is above the outline"), Placed.Bottom <= Target.Top);
			TestEqual(TEXT("It is left-aligned with the outline"), Placed.Left, Target.Left);
		});

		It(TEXT("stays on screen for a widget flush against the top"), [this, OverlaySize, LabelSize]()
		{
			const FSlateRect Target(100.0f, 0.0f, 400.0f, 100.0f);
			const FSlateRect Placed = PlaceOverlayLabel(Target, LabelSize, OverlaySize, {});

			TestTrue(TEXT("The label does not run off the top"), Placed.Top >= 0.0f);
			TestTrue(TEXT("It falls back inside the outline rather than above it"), Placed.Top >= Target.Top);
		});

		It(TEXT("clamps a label that would run off the right edge"), [this, OverlaySize, LabelSize]()
		{
			const FSlateRect Target(OverlaySize.X - 20.0f, 500.0f, OverlaySize.X, 600.0f);
			const FSlateRect Placed = PlaceOverlayLabel(Target, LabelSize, OverlaySize, {});

			TestTrue(TEXT("The label stays within the viewport width"), Placed.Right <= OverlaySize.X);
			TestTrue(TEXT("It is shifted left to fit"), Placed.Left < Target.Left);
		});

		It(TEXT("clamps a label that would run off the bottom"), [this, OverlaySize, LabelSize]()
		{
			const FSlateRect Target(100.0f, OverlaySize.Y - 4.0f, 400.0f, OverlaySize.Y);
			const FSlateRect Placed = PlaceOverlayLabel(Target, LabelSize, OverlaySize, {});

			TestTrue(TEXT("The label stays within the viewport height"), Placed.Bottom <= OverlaySize.Y);
		});

		It(TEXT("moves out of the way of an already-placed label"), [this, OverlaySize, LabelSize]()
		{
			// Two outlines sharing a top edge: the naive placement would put both labels on the
			// same pixels, which is the overlap the caller relies on this to resolve.
			const FSlateRect Target(100.0f, 500.0f, 400.0f, 600.0f);
			const FSlateRect First = PlaceOverlayLabel(Target, LabelSize, OverlaySize, {});
			const FSlateRect Second = PlaceOverlayLabel(Target, LabelSize, OverlaySize, { First });

			TestFalse(TEXT("The second label does not overlap the first"),
				FSlateRect::DoRectanglesIntersect(First, Second));
		});

		It(TEXT("keeps every label of a deep stack legible and on screen"), [this, OverlaySize, LabelSize]()
		{
			// A CommonUI stack nests many activatables at the same origin, so this is the realistic
			// worst case rather than a synthetic one.
			const FSlateRect Target(100.0f, 300.0f, 400.0f, 800.0f);

			TArray<FSlateRect> Occupied;
			for (int32 Index = 0; Index < 8; ++Index)
			{
				const FSlateRect Placed = PlaceOverlayLabel(Target, LabelSize, OverlaySize, Occupied);
				for (const FSlateRect& Existing : Occupied)
				{
					TestFalse(FString::Printf(TEXT("Label %d does not overlap an earlier one"), Index),
						FSlateRect::DoRectanglesIntersect(Placed, Existing));
				}
				TestTrue(FString::Printf(TEXT("Label %d stays on screen"), Index),
					Placed.Top >= 0.0f && Placed.Bottom <= OverlaySize.Y
					&& Placed.Left >= 0.0f && Placed.Right <= OverlaySize.X);
				Occupied.Add(Placed);
			}
		});

		It(TEXT("avoids the region the legend reserves"), [this, OverlaySize, LabelSize]()
		{
			// A widget in the top-left corner competes with the legend; the legend wins because it is
			// what makes a screenshot self-describing.
			const FSlateRect LegendRect(8.0f, 8.0f, 300.0f, 160.0f);
			const FSlateRect Target(8.0f, 8.0f, 400.0f, 200.0f);
			const FSlateRect Placed = PlaceOverlayLabel(Target, LabelSize, OverlaySize, { LegendRect });

			TestFalse(TEXT("The label does not land under the legend"),
				FSlateRect::DoRectanglesIntersect(Placed, LegendRect));
		});

		It(TEXT("still returns an on-screen rect when the label cannot fit anywhere"), [this]()
		{
			// Degenerate viewport: placement must not return something wildly off screen, since the
			// caller draws whatever comes back.
			const FVector2f TinyOverlay(50.0f, 20.0f);
			const FVector2f OversizedLabel(200.0f, 14.0f);
			const FSlateRect Target(0.0f, 0.0f, 50.0f, 20.0f);
			const FSlateRect Placed = PlaceOverlayLabel(Target, OversizedLabel, TinyOverlay, {});

			TestEqual(TEXT("It is pinned to the left edge"), Placed.Left, 0.0f);
			TestTrue(TEXT("It is pinned within the available height"), Placed.Top >= 0.0f && Placed.Top <= TinyOverlay.Y);
		});
	});

	Describe(TEXT("TreeGraph snapshot to graph"), [this]()
	{
		It(TEXT("builds parent and child links from the snapshot's parent indexes"), [this]()
		{
			const FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(MakeTwoRootSnapshot());

			if (!TestEqual(TEXT("Six nodes"), Graph.Nodes.Num(), 6) || !TestEqual(TEXT("Two roots"), Graph.Roots.Num(), 2))
			{
				return;
			}

			const int32 RootMenu = FindNode(Graph, TEXT("RootMenu"));
			const int32 Screen = FindNode(Graph, TEXT("Screen"));
			const int32 Tab = FindNode(Graph, TEXT("Tab"));
			const int32 OtherRoot = FindNode(Graph, TEXT("OtherRoot"));
			const int32 OtherChild = FindNode(Graph, TEXT("OtherChild"));
			const int32 Passthrough = FindNode(Graph, TEXT("Passthrough"));
			if (!TestTrue(TEXT("All six nodes are in the graph"), RootMenu != INDEX_NONE && Screen != INDEX_NONE && Tab != INDEX_NONE && OtherRoot != INDEX_NONE && OtherChild != INDEX_NONE && Passthrough != INDEX_NONE))
			{
				return;
			}

			TestEqual(TEXT("RootMenu is the first root"), Graph.Roots[0].NodeIndex, RootMenu);
			TestTrue(TEXT("The root the snapshot named active is flagged"), Graph.Roots[0].bIsActiveRoot);
			TestEqual(TEXT("RootMenu has one child"), Graph.Nodes[RootMenu].Children, TArray<int32>{ Screen });
			TestEqual(TEXT("Screen hangs under RootMenu"), Graph.Nodes[Screen].Parent, RootMenu);
			TestEqual(TEXT("Screen has one child"), Graph.Nodes[Screen].Children, TArray<int32>{ Tab });
			TestEqual(TEXT("Tab is two levels deep"), Graph.Nodes[Tab].Depth, 2);
			TestEqual(TEXT("Tab hangs under Screen"), Graph.Nodes[Tab].Parent, Screen);

			TestEqual(TEXT("OtherRoot is the second root"), Graph.Roots[1].NodeIndex, OtherRoot);
			TestFalse(TEXT("The second root is not marked active"), Graph.Roots[1].bIsActiveRoot);
			TestEqual(TEXT("OtherRoot kind"), Graph.Roots[1].Kind, ECommonUITreeGraphRootKind::Standard);
			TestEqual(TEXT("OtherRoot has no domain"), Graph.Roots[1].DomainName, FString());
			TestEqual(TEXT("OtherRoot has two children"), Graph.Nodes[OtherRoot].Children, TArray<int32>{ OtherChild, Passthrough });
			TestEqual(TEXT("Passthrough hangs under OtherRoot"), Graph.Nodes[Passthrough].Parent, OtherRoot);
			TestEqual(TEXT("Roots have no parent"), Graph.Nodes[OtherRoot].Parent, static_cast<int32>(INDEX_NONE));
		});

		It(TEXT("copies activation, layer, binding count and focus support from each node"), [this]()
		{
			const FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(MakeTwoRootSnapshot());

			const int32 Screen = FindNode(Graph, TEXT("Screen"));
			const int32 Passthrough = FindNode(Graph, TEXT("Passthrough"));
			if (!TestTrue(TEXT("Both nodes are in the graph"), Screen != INDEX_NONE && Passthrough != INDEX_NONE))
			{
				return;
			}

			TestTrue(TEXT("Screen is activated"), Graph.Nodes[Screen].bIsActivated);
			TestEqual(TEXT("Screen paint layer"), Graph.Nodes[Screen].PaintLayer, 1401);
			TestEqual(TEXT("Screen binding count"), Graph.Nodes[Screen].NumBindings, 2);
			TestTrue(TEXT("Screen supports activation focus"), Graph.Nodes[Screen].bSupportsActivationFocus);
			TestFalse(TEXT("Screen is a real node"), Graph.Nodes[Screen].bIsInvalid);

			TestFalse(TEXT("Passthrough is deactivated"), Graph.Nodes[Passthrough].bIsActivated);
			TestEqual(TEXT("Passthrough has no layer"), Graph.Nodes[Passthrough].PaintLayer, static_cast<int32>(INDEX_NONE));
			TestFalse(TEXT("Passthrough opts out of activation focus"), Graph.Nodes[Passthrough].bSupportsActivationFocus);
		});

		It(TEXT("gives each node its own bindings"), [this]()
		{
			const FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(MakeTwoRootSnapshot());
			const FCommonUITreeGraphNode* Screen = FindNodeChecked(Graph, TEXT("Screen"));
			const FCommonUITreeGraphNode* RootMenu = FindNodeChecked(Graph, TEXT("RootMenu"));
			if (Screen && TestEqual(TEXT("Screen has two bindings"), Screen->Bindings.Num(), 2))
			{
				TestEqual(TEXT("First binding action"), Screen->Bindings[0].ActionName, FString(TEXT("Back")));
				TestEqual(TEXT("First binding mode"), Screen->Bindings[0].InputMode, FString(TEXT("Menu")));
				TestTrue(TEXT("First binding shows in the action bar"), Screen->Bindings[0].bDisplayInActionBar);
				TestEqual(TEXT("Second binding action"), Screen->Bindings[1].ActionName, FString(TEXT("Confirm")));
				TestFalse(TEXT("Second binding hidden from the action bar"), Screen->Bindings[1].bDisplayInActionBar);
			}
			if (RootMenu)
			{
				TestEqual(TEXT("Its parent holds none of them"), RootMenu->Bindings.Num(), 0);
			}
		});

		It(TEXT("makes a root with a domain name an action-domain root"), [this]()
		{
			FTreeSnapshotBuilder Builder;
			Builder.Domain(TEXT("HUD")).Add(0, TEXT("HudRoot")).Add(1, TEXT("HudChild"));
			Builder.Domain(TEXT("Menu")).ActiveRoot().Add(0, TEXT("MenuRoot"));
			const FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(Builder.Snapshot);

			if (!TestEqual(TEXT("Three nodes"), Graph.Nodes.Num(), 3) || !TestEqual(TEXT("Two roots"), Graph.Roots.Num(), 2))
			{
				return;
			}
			TestEqual(TEXT("First root kind"), Graph.Roots[0].Kind, ECommonUITreeGraphRootKind::ActionDomain);
			TestEqual(TEXT("First root domain"), Graph.Roots[0].DomainName, FString(TEXT("HUD")));
			TestEqual(TEXT("First root node"), Graph.Nodes[Graph.Roots[0].NodeIndex].WidgetName, FString(TEXT("HudRoot")));
			if (const FCommonUITreeGraphNode* HudChild = FindNodeChecked(Graph, TEXT("HudChild")))
			{
				TestEqual(TEXT("HudChild hangs under HudRoot"), HudChild->Parent, Graph.Roots[0].NodeIndex);
			}
			TestEqual(TEXT("Second root domain"), Graph.Roots[1].DomainName, FString(TEXT("Menu")));
			TestFalse(TEXT("The root outside the active domain is not flagged"), Graph.Roots[0].bIsActiveRoot);
			TestTrue(TEXT("The active domain root is flagged"), Graph.Roots[1].bIsActiveRoot);
		});

		It(TEXT("keeps an invalid node as a placeholder"), [this]()
		{
			FTreeSnapshotBuilder Builder;
			Builder.Add(0, TEXT("Root"));
			Builder.Add(1, TEXT("Gone")).Invalid(3);
			Builder.Add(1, TEXT("Sibling"), false);
			const FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(Builder.Snapshot);

			if (!TestEqual(TEXT("Three nodes"), Graph.Nodes.Num(), 3))
			{
				return;
			}
			TestTrue(TEXT("The placeholder is flagged invalid"), Graph.Nodes[1].bIsInvalid);
			TestEqual(TEXT("The placeholder stands in for the name it lost"), Graph.Nodes[1].WidgetName, FString(CommonUITreeGraph::InvalidNodeName));
			TestEqual(TEXT("Its binding count comes through"), Graph.Nodes[1].NumBindings, 3);
			TestFalse(TEXT("It is not activated"), Graph.Nodes[1].bIsActivated);
			TestEqual(TEXT("It keeps its place in the tree"), Graph.Nodes[1].Parent, 0);
			TestEqual(TEXT("The sibling after it is parented normally"), Graph.Nodes[2].Parent, 0);
			TestFalse(TEXT("Real nodes are not flagged"), Graph.Nodes[0].bIsInvalid || Graph.Nodes[2].bIsInvalid);
		});

		It(TEXT("orphans a node whose parent does not precede it"), [this]()
		{
			// Every walk over the graph, MakeNodeKey included, assumes the parent chain shortens; a
			// forward or self reference would otherwise close a cycle and never terminate.
			FTreeSnapshotBuilder Builder;
			Builder.Add(0, TEXT("Root")).Add(1, TEXT("Forward")).Add(1, TEXT("Self"));
			Builder.Snapshot.TreeNodes[1].ParentIndex = 2;
			Builder.Snapshot.TreeNodes[2].ParentIndex = 2;
			const FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(Builder.Snapshot);

			if (!TestEqual(TEXT("Three nodes"), Graph.Nodes.Num(), 3))
			{
				return;
			}
			TestEqual(TEXT("A forward reference is dropped"), Graph.Nodes[1].Parent, static_cast<int32>(INDEX_NONE));
			TestEqual(TEXT("A self reference is dropped"), Graph.Nodes[2].Parent, static_cast<int32>(INDEX_NONE));
			TestEqual(TEXT("Neither is listed as a child"), Graph.Nodes[0].Children.Num(), 0);
			TestEqual(TEXT("An orphan is keyed by its own name"), CommonUITreeGraph::MakeNodeKey(Graph, 1), FString(TEXT("Forward")));
		});

		It(TEXT("drops a root whose node index is out of range"), [this]()
		{
			FTreeSnapshotBuilder Builder;
			Builder.Add(0, TEXT("Root"));
			Builder.Snapshot.TreeRoots.AddDefaulted_GetRef().NodeIndex = 7;
			const FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(Builder.Snapshot);

			TestEqual(TEXT("The node is still built"), Graph.Nodes.Num(), 1);
			if (TestEqual(TEXT("Only the root that resolves is kept"), Graph.Roots.Num(), 1))
			{
				TestEqual(TEXT("It is the one that resolves"), Graph.Roots[0].NodeIndex, 0);
			}
		});

		It(TEXT("returns an empty graph for a snapshot carrying no tree"), [this]()
		{
			const FCommonUITreeGraph Empty = CommonUITreeGraph::BuildGraphFromSnapshot(FCommonUITreeSnapshot());
			TestEqual(TEXT("No nodes"), Empty.Nodes.Num(), 0);
			TestEqual(TEXT("No roots"), Empty.Roots.Num(), 0);
		});
	});

	Describe(TEXT("TreeGraph classification"), [this]()
	{
		It(TEXT("ranks Deactivated below ActivatedOutsideActiveRoot below Activated below Leafmost"), [this]()
		{
			TestTrue(TEXT("Deactivated ranks lowest"),
				ECommonUITreeGraphNodeState::Deactivated < ECommonUITreeGraphNodeState::ActivatedOutsideActiveRoot);
			TestTrue(TEXT("Outside the active root ranks below activated"),
				ECommonUITreeGraphNodeState::ActivatedOutsideActiveRoot < ECommonUITreeGraphNodeState::Activated);
			TestTrue(TEXT("Activated ranks below leafmost"),
				ECommonUITreeGraphNodeState::Activated < ECommonUITreeGraphNodeState::Leafmost);

			TestEqual(TEXT("Deactivated name"), FString(LexToString(ECommonUITreeGraphNodeState::Deactivated)), FString(TEXT("Deactivated")));
			TestEqual(TEXT("Outside name"), FString(LexToString(ECommonUITreeGraphNodeState::ActivatedOutsideActiveRoot)), FString(TEXT("ActivatedOutsideActiveRoot")));
			TestEqual(TEXT("Activated name"), FString(LexToString(ECommonUITreeGraphNodeState::Activated)), FString(TEXT("Activated")));
			TestEqual(TEXT("Leafmost name"), FString(LexToString(ECommonUITreeGraphNodeState::Leafmost)), FString(TEXT("Leafmost")));

			const FCommonUITreeGraph Graph = MakeClassifiedTwoRootGraph(TEXT("Screen"));
			const FCommonUITreeGraphNode* Tab = FindNodeChecked(Graph, TEXT("Tab"));
			const FCommonUITreeGraphNode* OtherChild = FindNodeChecked(Graph, TEXT("OtherChild"));
			const FCommonUITreeGraphNode* RootMenu = FindNodeChecked(Graph, TEXT("RootMenu"));
			const FCommonUITreeGraphNode* Screen = FindNodeChecked(Graph, TEXT("Screen"));
			if (!Tab || !OtherChild || !RootMenu || !Screen)
			{
				return;
			}
			TestEqual(TEXT("A deactivated node under the active root"), Tab->State, ECommonUITreeGraphNodeState::Deactivated);
			TestEqual(TEXT("An activated node under another root"), OtherChild->State, ECommonUITreeGraphNodeState::ActivatedOutsideActiveRoot);
			TestEqual(TEXT("An activated node under the active root"), RootMenu->State, ECommonUITreeGraphNodeState::Activated);
			TestEqual(TEXT("The leafmost node"), Screen->State, ECommonUITreeGraphNodeState::Leafmost);
		});

		It(TEXT("marks every activated node under a non-active root as outside the active root"), [this]()
		{
			const FCommonUITreeGraph Graph = MakeClassifiedTwoRootGraph(TEXT(""));
			const FCommonUITreeGraphNode* OtherRoot = FindNodeChecked(Graph, TEXT("OtherRoot"));
			const FCommonUITreeGraphNode* OtherChild = FindNodeChecked(Graph, TEXT("OtherChild"));
			const FCommonUITreeGraphNode* Passthrough = FindNodeChecked(Graph, TEXT("Passthrough"));
			const FCommonUITreeGraphNode* Screen = FindNodeChecked(Graph, TEXT("Screen"));
			const FCommonUITreeGraphNode* RootMenu = FindNodeChecked(Graph, TEXT("RootMenu"));
			if (!OtherRoot || !OtherChild || !Passthrough || !Screen || !RootMenu)
			{
				return;
			}
			TestEqual(TEXT("The non-active root itself"), OtherRoot->State, ECommonUITreeGraphNodeState::ActivatedOutsideActiveRoot);
			TestEqual(TEXT("Its activated child"), OtherChild->State, ECommonUITreeGraphNodeState::ActivatedOutsideActiveRoot);
			TestEqual(TEXT("Its deactivated child stays deactivated"), Passthrough->State, ECommonUITreeGraphNodeState::Deactivated);
			TestEqual(TEXT("The active root's activated child is plain activated"), Screen->State, ECommonUITreeGraphNodeState::Activated);
			TestTrue(TEXT("The active root carries the flag"), RootMenu->bIsActiveRootNode);
			TestFalse(TEXT("The other root does not"), OtherRoot->bIsActiveRootNode);
		});

		It(TEXT("keeps the active root flag when the root is also leafmost"), [this]()
		{
			const FCommonUITreeGraph Graph = MakeClassifiedTwoRootGraph(TEXT("RootMenu"));
			const FCommonUITreeGraphNode* RootMenu = FindNodeChecked(Graph, TEXT("RootMenu"));
			if (!RootMenu)
			{
				return;
			}
			TestEqual(TEXT("Leafmost wins the state"), RootMenu->State, ECommonUITreeGraphNodeState::Leafmost);
			TestTrue(TEXT("The active root flag survives"), RootMenu->bIsActiveRootNode);
		});

		It(TEXT("matches focus by owning object name and captions it with the UMG widget and class"), [this]()
		{
			FCommonUIFocusState FocusState;
			FocusState.FocusedOwningActivatableName = TEXT("Screen");
			FocusState.FocusedOwningActivatableClass = TEXT("WBP_Screen_C");
			FocusState.FocusedUMGWidgetName = TEXT("ConfirmButton");
			FocusState.FocusedUMGWidgetClass = TEXT("CommonButtonBase");
			FocusState.FocusedSlateWidgetType = TEXT("SButton");

			const FCommonUITreeGraphFocusInput Focus = CommonUITreeGraph::MakeFocusInput(FocusState);
			TestEqual(TEXT("The caption prefers the UMG widget and class"), Focus.Caption, FString(TEXT("ConfirmButton (CommonButtonBase)")));

			const FCommonUITreeGraph Graph = MakeClassifiedTwoRootGraph(TEXT("Screen"), Focus);
			const FCommonUITreeGraphNode* Screen = FindNodeChecked(Graph, TEXT("Screen"));
			if (!Screen)
			{
				return;
			}
			TestTrue(TEXT("The owner owns focus"), Screen->bOwnsFocus);
			TestFalse(TEXT("An object-name hit is exact"), Screen->bFocusMatchedByClass);
			TestEqual(TEXT("The owner carries the caption"), Screen->FocusCaption, Focus.Caption);
			TestEqual(TEXT("Focus does not overwrite the state"), Screen->State, ECommonUITreeGraphNodeState::Leafmost);

			int32 Owners = 0;
			for (const FCommonUITreeGraphNode& Node : Graph.Nodes)
			{
				Owners += Node.bOwnsFocus ? 1 : 0;
			}
			TestEqual(TEXT("Exactly one node owns focus"), Owners, 1);
		});

		It(TEXT("falls back to a class-name match flagged as inexact"), [this]()
		{
			FTreeSnapshotBuilder Builder;
			Builder.Add(0, TEXT("WBP_Screen_C_0")).Add(1, TEXT("WBP_Screen_CX")).Add(1, TEXT("Renamed"));

			FCommonUITreeGraphFocusInput ByClass;
			ByClass.OwnerName = TEXT("NotInTheTree");
			ByClass.OwnerClass = TEXT("WBP_Screen_C");
			ByClass.Caption = TEXT("Anything");

			FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(Builder.Snapshot);
			CommonUITreeGraph::ClassifyNodes(Graph, TEXT(""), ByClass);
			TestTrue(TEXT("The default-named instance is matched by class"), Graph.Nodes[0].bOwnsFocus);
			TestTrue(TEXT("The class match is flagged inexact"), Graph.Nodes[0].bFocusMatchedByClass);
			TestEqual(TEXT("The class match still carries the caption"), Graph.Nodes[0].FocusCaption, FString(TEXT("Anything")));
			TestFalse(TEXT("A name that merely shares the class prefix is not matched"), Graph.Nodes[1].bOwnsFocus);
			TestFalse(TEXT("An unrelated name is not matched"), Graph.Nodes[2].bOwnsFocus);

			FCommonUITreeGraphFocusInput ByName = ByClass;
			ByName.OwnerName = TEXT("Renamed");
			CommonUITreeGraph::ClassifyNodes(Graph, TEXT(""), ByName);
			TestTrue(TEXT("An object-name hit wins"), Graph.Nodes[2].bOwnsFocus);
			TestFalse(TEXT("An object-name hit is exact"), Graph.Nodes[2].bFocusMatchedByClass);
			TestFalse(TEXT("The class fallback is skipped once the name matched"), Graph.Nodes[0].bOwnsFocus);
		});

		It(TEXT("builds the caption from the Slate type when there is no UMG widget"), [this]()
		{
			FCommonUIFocusState SlateOnly;
			SlateOnly.FocusedSlateWidgetType = TEXT("SButton");
			TestEqual(TEXT("Slate type caption"), CommonUITreeGraph::MakeFocusCaption(SlateOnly), FString(TEXT("SButton (Slate)")));

			FCommonUIFocusState ClassOnly;
			ClassOnly.FocusedUMGWidgetClass = TEXT("CommonButtonBase");
			ClassOnly.FocusedSlateWidgetType = TEXT("SButton");
			TestEqual(TEXT("UMG class outranks the Slate type"), CommonUITreeGraph::MakeFocusCaption(ClassOnly), FString(TEXT("CommonButtonBase")));

			FCommonUIFocusState NameOnly;
			NameOnly.FocusedUMGWidgetName = TEXT("ConfirmButton");
			TestEqual(TEXT("UMG name alone stands by itself"), CommonUITreeGraph::MakeFocusCaption(NameOnly), FString(TEXT("ConfirmButton")));

			TestEqual(TEXT("No focus yields no caption"), CommonUITreeGraph::MakeFocusCaption(FCommonUIFocusState()), FString());
		});
	});

	Describe(TEXT("TreeGraph visibility and layout"), [this]()
	{
		It(TEXT("hides deactivated nodes with their subtrees when asked"), [this]()
		{
			FTreeSnapshotBuilder Builder;
			Builder.Add(0, TEXT("Root"))
				.Add(1, TEXT("Off"), false)
				.Add(2, TEXT("Under"))
				.Add(1, TEXT("On"));
			FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(Builder.Snapshot);
			CommonUITreeGraph::ClassifyNodes(Graph, TEXT(""), FCommonUITreeGraphFocusInput());

			FCommonUITreeGraphPrefs Prefs;
			const TSet<FString> NoneCollapsed;
			TestEqual(TEXT("Everything is shown by default"), CommonUITreeGraph::BuildVisibleNodes(Graph, Prefs, NoneCollapsed).List.Num(), 4);

			Prefs.bShowDeactivated = false;
			const FCommonUITreeGraphVisible Visible = CommonUITreeGraph::BuildVisibleNodes(Graph, Prefs, NoneCollapsed);
			TestEqual(TEXT("The deactivated node and its activated child are gone"), Visible.List.Num(), 2);
			TestNull(TEXT("The deactivated node is not listed"), FindVisible(Graph, Visible, TEXT("Off")));
			TestNull(TEXT("Its activated child goes with it"), FindVisible(Graph, Visible, TEXT("Under")));
			const FCommonUITreeGraphVisible::FEntry* On = FindVisible(Graph, Visible, TEXT("On"));
			if (TestNotNull(TEXT("The activated sibling stays"), On))
			{
				TestEqual(TEXT("It is still parented to the root"), On->Parent, 0);
			}
		});

		It(TEXT("applies the depth limit"), [this]()
		{
			const FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(MakeWideSnapshot());
			const TSet<FString> NoneCollapsed;
			FCommonUITreeGraphPrefs Prefs;

			TestEqual(TEXT("Depth limit 0 shows the whole tree"), CommonUITreeGraph::BuildVisibleNodes(Graph, Prefs, NoneCollapsed).List.Num(), 21);

			Prefs.MaxDepth = 2;
			const FCommonUITreeGraphVisible TwoLevels = CommonUITreeGraph::BuildVisibleNodes(Graph, Prefs, NoneCollapsed);
			TestEqual(TEXT("Depth limit 2 shows the root and its branches"), TwoLevels.List.Num(), 6);
			TestNull(TEXT("Leaves are hidden"), FindVisible(Graph, TwoLevels, TEXT("Leaf0_0")));
			const FCommonUITreeGraphVisible::FEntry* Branch = FindVisible(Graph, TwoLevels, TEXT("Branch0"));
			if (TestNotNull(TEXT("Branches are shown"), Branch))
			{
				TestFalse(TEXT("A branch cut by the depth limit offers no chevron"), Branch->bHasChildren);
				TestFalse(TEXT("A depth cut is not a collapse"), Branch->bCollapsed);
				TestEqual(TEXT("A depth cut counts the children it hides"), Branch->HiddenChildren, 1);
			}

			Prefs.MaxDepth = 1;
			TestEqual(TEXT("Depth limit 1 shows only the root"), CommonUITreeGraph::BuildVisibleNodes(Graph, Prefs, NoneCollapsed).List.Num(), 1);
		});

		It(TEXT("reports hidden child counts for collapsed nodes and keeps roots open under collapse all"), [this]()
		{
			const FCommonUITreeGraph Graph = MakeClassifiedTwoRootGraph(TEXT(""));

			TSet<FString> Collapsed;
			Collapsed.Add(TEXT("RootMenu"));
			CommonUITreeGraph::CollapseAll(Graph, Collapsed);
			TestEqual(TEXT("Only the one non-root node with children is collapsed"), Collapsed.Num(), 1);
			TestTrue(TEXT("Screen is collapsed, keyed by its path"), Collapsed.Contains(TEXT("RootMenu/Screen")));
			TestFalse(TEXT("Roots stay open"), Collapsed.Contains(TEXT("RootMenu")) || Collapsed.Contains(TEXT("OtherRoot")));

			const FCommonUITreeGraphVisible Visible = CommonUITreeGraph::BuildVisibleNodes(Graph, FCommonUITreeGraphPrefs(), Collapsed);
			TestEqual(TEXT("The collapsed node's child is not listed"), Visible.List.Num(), 5);
			TestNull(TEXT("Tab is hidden"), FindVisible(Graph, Visible, TEXT("Tab")));
			const FCommonUITreeGraphVisible::FEntry* Screen = FindVisible(Graph, Visible, TEXT("Screen"));
			if (TestNotNull(TEXT("Screen is listed"), Screen))
			{
				TestEqual(TEXT("Screen reports its hidden child"), Screen->HiddenChildren, 1);
				TestEqual(TEXT("Screen has no visible children"), Screen->Children.Num(), 0);
				TestTrue(TEXT("Screen still has children"), Screen->bHasChildren);
				TestTrue(TEXT("Screen is marked collapsed"), Screen->bCollapsed);
			}
			const FCommonUITreeGraphVisible::FEntry* OtherRoot = FindVisible(Graph, Visible, TEXT("OtherRoot"));
			if (TestNotNull(TEXT("OtherRoot is listed"), OtherRoot))
			{
				TestEqual(TEXT("An open node hides nothing"), OtherRoot->HiddenChildren, 0);
				TestEqual(TEXT("An open node keeps its children"), OtherRoot->Children.Num(), 2);
			}
		});

		It(TEXT("lays out the wide dump with no overlapping nodes at any depth"), [this]()
		{
			const FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(MakeWideSnapshot());
			const FCommonUITreeGraphPrefs Prefs;
			FCommonUITreeGraphVisible Visible = CommonUITreeGraph::BuildVisibleNodes(Graph, Prefs, TSet<FString>());
			const FBox2f Bounds = CommonUITreeGraph::LayoutTree(Visible, Prefs);

			if (!TestEqual(TEXT("Every node is laid out"), Visible.List.Num(), 21))
			{
				return;
			}

			const float MinSpacing = Prefs.NodeWidth + Prefs.SiblingGap - 0.01f;
			for (int32 First = 0; First < Visible.List.Num(); ++First)
			{
				for (int32 Second = First + 1; Second < Visible.List.Num(); ++Second)
				{
					const FCommonUITreeGraphVisible::FEntry& A = Visible.List[First];
					const FCommonUITreeGraphVisible::FEntry& B = Visible.List[Second];
					if (A.Depth == B.Depth)
					{
						TestTrue(FString::Printf(TEXT("Slots %d and %d at depth %d are a full node plus gap apart"), First, Second, A.Depth),
							FMath::Abs(A.X - B.X) >= MinSpacing);
					}
				}
				TestTrue(FString::Printf(TEXT("Slot %d lies inside the bounds"), First),
					Bounds.IsInsideOrOn(FVector2f(Visible.List[First].X, Visible.List[First].Y))
					&& Bounds.IsInsideOrOn(FVector2f(Visible.List[First].X + Prefs.NodeWidth, Visible.List[First].Y + Prefs.NodeHeight)));
			}
			TestEqual(TEXT("The first leaf sits at the origin cross-axis"), Bounds.Min.X, 0.0f);
			TestEqual(TEXT("The root sits at the origin main-axis"), Bounds.Min.Y, 0.0f);
			TestEqual(TEXT("Bounds span three levels"), Bounds.Max.Y, 2.0f * (Prefs.NodeHeight + Prefs.LevelGap) + Prefs.NodeHeight);
		});

		It(TEXT("centers every parent over its first and last child"), [this]()
		{
			const FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(MakeWideSnapshot());
			const FCommonUITreeGraphPrefs Prefs;
			FCommonUITreeGraphVisible Visible = CommonUITreeGraph::BuildVisibleNodes(Graph, Prefs, TSet<FString>());
			CommonUITreeGraph::LayoutTree(Visible, Prefs);

			int32 Parents = 0;
			for (int32 Slot = 0; Slot < Visible.List.Num(); ++Slot)
			{
				const FCommonUITreeGraphVisible::FEntry& Entry = Visible.List[Slot];
				TestEqual(FString::Printf(TEXT("Slot %d main axis follows its depth"), Slot), Entry.Y, Entry.Depth * (Prefs.NodeHeight + Prefs.LevelGap));
				if (Entry.Children.Num() == 0)
				{
					continue;
				}
				++Parents;
				const float First = Visible.List[Entry.Children[0]].X;
				const float Last = Visible.List[Entry.Children.Last()].X;
				TestEqual(FString::Printf(TEXT("Slot %d is centered over its children"), Slot), Entry.X, (First + Last) * 0.5f);
			}
			TestEqual(TEXT("The root and five branches were checked"), Parents, 6);
		});

		It(TEXT("left-to-right layout swaps the axes"), [this]()
		{
			const FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(MakeWideSnapshot());
			FCommonUITreeGraphPrefs Prefs;
			Prefs.Orientation = ECommonUITreeGraphOrientation::LeftToRight;
			FCommonUITreeGraphVisible Visible = CommonUITreeGraph::BuildVisibleNodes(Graph, Prefs, TSet<FString>());
			const FBox2f Bounds = CommonUITreeGraph::LayoutTree(Visible, Prefs);

			const float MinSpacing = Prefs.NodeHeight + Prefs.SiblingGap - 0.01f;
			for (int32 Slot = 0; Slot < Visible.List.Num(); ++Slot)
			{
				const FCommonUITreeGraphVisible::FEntry& Entry = Visible.List[Slot];
				TestEqual(FString::Printf(TEXT("Slot %d advances along X with depth"), Slot), Entry.X, Entry.Depth * (Prefs.NodeWidth + Prefs.LevelGap));
				for (int32 ChildIndex = 1; ChildIndex < Entry.Children.Num(); ++ChildIndex)
				{
					TestTrue(FString::Printf(TEXT("Slot %d's siblings are spaced along Y"), Slot),
						Visible.List[Entry.Children[ChildIndex]].Y - Visible.List[Entry.Children[ChildIndex - 1]].Y >= MinSpacing);
				}
				if (Entry.Children.Num() > 0)
				{
					const float First = Visible.List[Entry.Children[0]].Y;
					const float Last = Visible.List[Entry.Children.Last()].Y;
					TestEqual(FString::Printf(TEXT("Slot %d is centered along Y"), Slot), Entry.Y, (First + Last) * 0.5f);
				}
			}
			TestEqual(TEXT("Bounds span three levels along X"), Bounds.Max.X, 2.0f * (Prefs.NodeWidth + Prefs.LevelGap) + Prefs.NodeWidth);
		});

		It(TEXT("reveal ancestors reopens every collapsed ancestor and reports whether anything changed"), [this]()
		{
			const FCommonUITreeGraph Graph = MakeClassifiedTwoRootGraph(TEXT(""));
			const int32 Tab = FindNode(Graph, TEXT("Tab"));

			TSet<FString> Collapsed;
			Collapsed.Add(TEXT("RootMenu"));
			Collapsed.Add(TEXT("RootMenu/Screen"));
			TestTrue(TEXT("Revealing reports a change"), CommonUITreeGraph::RevealAncestors(Graph, Tab, Collapsed));
			TestEqual(TEXT("Both ancestors are reopened"), Collapsed.Num(), 0);
			TestFalse(TEXT("Revealing again reports no change"), CommonUITreeGraph::RevealAncestors(Graph, Tab, Collapsed));

			Collapsed.Add(TEXT("OtherRoot"));
			TestFalse(TEXT("An unrelated collapsed node is not a change"), CommonUITreeGraph::RevealAncestors(Graph, Tab, Collapsed));
			TestTrue(TEXT("The unrelated node stays collapsed"), Collapsed.Contains(TEXT("OtherRoot")));

			Collapsed.Add(TEXT("RootMenu/Screen"));
			TestFalse(TEXT("A node's own collapse is not an ancestor"), CommonUITreeGraph::RevealAncestors(Graph, FindNode(Graph, TEXT("Screen")), Collapsed));
			TestTrue(TEXT("The node itself stays collapsed"), Collapsed.Contains(TEXT("RootMenu/Screen")));
		});
	});

	Describe(TEXT("TreeGraph view"), [this]()
	{
		It(TEXT("fit frames the bounds inside the canvas within the scale limits"), [this]()
		{
			const FVector2f Canvas(800.0f, 600.0f);

			FCommonUITreeGraphView View;
			View.Fit(FBox2f(FVector2f(0.0f, 0.0f), FVector2f(1000.0f, 500.0f)), Canvas);
			TestEqual(TEXT("Scale is the tighter of the two axes with a 60 px margin"), View.Scale, 0.74f);
			const FVector2f TopLeft = View.GraphToCanvas(FVector2f(0.0f, 0.0f));
			const FVector2f BottomRight = View.GraphToCanvas(FVector2f(1000.0f, 500.0f));
			TestTrue(TEXT("The bounds start inside the canvas"), TopLeft.X >= 0.0f && TopLeft.Y >= 0.0f);
			TestTrue(TEXT("The bounds end inside the canvas"), BottomRight.X <= Canvas.X && BottomRight.Y <= Canvas.Y);
			TestEqual(TEXT("The bounds are centered horizontally"), TopLeft.X, Canvas.X - BottomRight.X);
			TestEqual(TEXT("The bounds are centered vertically"), TopLeft.Y, Canvas.Y - BottomRight.Y);

			FCommonUITreeGraphView Tiny;
			Tiny.Fit(FBox2f(FVector2f(0.0f, 0.0f), FVector2f(10.0f, 10.0f)), Canvas);
			TestEqual(TEXT("A tiny tree is not blown up past 1.6"), Tiny.Scale, 1.6f);

			FCommonUITreeGraphView Huge;
			Huge.Fit(FBox2f(FVector2f(-500.0f, -500.0f), FVector2f(100000.0f, 100000.0f)), Canvas);
			TestEqual(TEXT("A huge tree is not shrunk below 0.08"), Huge.Scale, 0.08f);
		});

		It(TEXT("zoom keeps the point under the cursor stationary and clamps to 0.06..3"), [this]()
		{
			FCommonUITreeGraphView View;
			const FVector2f Cursor(300.0f, 200.0f);
			const FVector2f Under = View.CanvasToGraph(Cursor);

			View.ZoomAt(Cursor, 1.0f);
			TestEqual(TEXT("One notch in multiplies the scale by 1.12"), View.Scale, 1.12f);
			const FVector2f After = View.GraphToCanvas(Under);
			TestEqual(TEXT("The graph point under the cursor stays put (X)"), After.X, Cursor.X, 0.01f);
			TestEqual(TEXT("The graph point under the cursor stays put (Y)"), After.Y, Cursor.Y, 0.01f);

			View.ZoomAt(Cursor, -1.0f);
			TestEqual(TEXT("One notch out undoes it"), View.Scale, 1.0f, 0.0001f);

			for (int32 Notch = 0; Notch < 50; ++Notch)
			{
				View.ZoomAt(Cursor, 1.0f);
			}
			TestEqual(TEXT("Zooming in stops at 3"), View.Scale, 3.0f);
			const FVector2f AtMax = View.GraphToCanvas(Under);
			TestEqual(TEXT("The anchor holds through the clamp (X)"), AtMax.X, Cursor.X, 0.01f);
			TestEqual(TEXT("The anchor holds through the clamp (Y)"), AtMax.Y, Cursor.Y, 0.01f);

			for (int32 Notch = 0; Notch < 200; ++Notch)
			{
				View.ZoomAt(Cursor, -1.0f);
			}
			TestEqual(TEXT("Zooming out stops at 0.06"), View.Scale, 0.06f);
		});

		It(TEXT("center snaps the scale to 1 only when it is outside 0.7..1.3"), [this]()
		{
			const FVector2f Canvas(800.0f, 600.0f);
			const FBox2f NodeRect(FVector2f(100.0f, 100.0f), FVector2f(300.0f, 146.0f));

			FCommonUITreeGraphView Readable;
			Readable.Scale = 0.9f;
			Readable.CenterOn(NodeRect, Canvas);
			TestEqual(TEXT("A readable scale is kept"), Readable.Scale, 0.9f);
			const FVector2f Center = Readable.GraphToCanvas(NodeRect.GetCenter());
			TestEqual(TEXT("The node center lands at the canvas center (X)"), Center.X, 400.0f, 0.01f);
			TestEqual(TEXT("The node center lands at the canvas center (Y)"), Center.Y, 300.0f, 0.01f);

			FCommonUITreeGraphView TooSmall;
			TooSmall.Scale = 0.2f;
			TooSmall.CenterOn(NodeRect, Canvas);
			TestEqual(TEXT("A speck is zoomed back to 1"), TooSmall.Scale, 1.0f);
			const FVector2f SnappedCenter = TooSmall.GraphToCanvas(NodeRect.GetCenter());
			TestEqual(TEXT("It is still centered after the snap (X)"), SnappedCenter.X, 400.0f, 0.01f);

			FCommonUITreeGraphView TooLarge;
			TooLarge.Scale = 2.0f;
			TooLarge.CenterOn(NodeRect, Canvas);
			TestEqual(TEXT("An oversized scale is brought back to 1"), TooLarge.Scale, 1.0f);

			FCommonUITreeGraphView Edge;
			Edge.Scale = 1.3f;
			Edge.CenterOn(NodeRect, Canvas);
			TestEqual(TEXT("The band is inclusive"), Edge.Scale, 1.3f);
		});
	});

	Describe(TEXT("TreeGraph hit testing"), [this]()
	{
		It(TEXT("resolves a graph point to the node under it and to nothing between nodes"), [this]()
		{
			const FCommonUITreeGraph Graph = MakeClassifiedTwoRootGraph(TEXT(""));
			const FCommonUITreeGraphPrefs Prefs;
			FCommonUITreeGraphVisible Visible = CommonUITreeGraph::BuildVisibleNodes(Graph, Prefs, TSet<FString>());
			CommonUITreeGraph::LayoutTree(Visible, Prefs);

			const FCommonUITreeGraphVisible::FEntry* Screen = FindVisible(Graph, Visible, TEXT("Screen"));
			const FCommonUITreeGraphVisible::FEntry* OtherChild = FindVisible(Graph, Visible, TEXT("OtherChild"));
			if (!TestNotNull(TEXT("Screen is visible"), Screen) || !TestNotNull(TEXT("OtherChild is visible"), OtherChild))
			{
				return;
			}

			const FVector2f ScreenCenter(Screen->X + Prefs.NodeWidth * 0.5f, Screen->Y + Prefs.NodeHeight * 0.5f);
			TestEqual(TEXT("The node center resolves to its slot"), CommonUITreeGraph::HitTestNode(Visible, Prefs, ScreenCenter), Visible.ByIndex[Screen->Source]);
			TestEqual(TEXT("The node corner resolves to its slot"), CommonUITreeGraph::HitTestNode(Visible, Prefs, FVector2f(Screen->X, Screen->Y)), Visible.ByIndex[Screen->Source]);

			const FVector2f BetweenSiblings(OtherChild->X + Prefs.NodeWidth + Prefs.SiblingGap * 0.5f, OtherChild->Y + Prefs.NodeHeight * 0.5f);
			TestEqual(TEXT("The gap between siblings resolves to nothing"), CommonUITreeGraph::HitTestNode(Visible, Prefs, BetweenSiblings), static_cast<int32>(INDEX_NONE));

			const FVector2f BetweenLevels(Screen->X + Prefs.NodeWidth * 0.5f, Screen->Y - Prefs.LevelGap * 0.5f);
			TestEqual(TEXT("The gap between levels resolves to nothing"), CommonUITreeGraph::HitTestNode(Visible, Prefs, BetweenLevels), static_cast<int32>(INDEX_NONE));
			TestEqual(TEXT("Far away resolves to nothing"), CommonUITreeGraph::HitTestNode(Visible, Prefs, FVector2f(-5000.0f, -5000.0f)), static_cast<int32>(INDEX_NONE));
		});

		It(TEXT("resolves the chevron box only on nodes with children"), [this]()
		{
			const FCommonUITreeGraph Graph = MakeClassifiedTwoRootGraph(TEXT(""));
			const FCommonUITreeGraphPrefs Prefs;
			FCommonUITreeGraphVisible Visible = CommonUITreeGraph::BuildVisibleNodes(Graph, Prefs, TSet<FString>());
			CommonUITreeGraph::LayoutTree(Visible, Prefs);

			const FCommonUITreeGraphVisible::FEntry* Screen = FindVisible(Graph, Visible, TEXT("Screen"));
			const FCommonUITreeGraphVisible::FEntry* Tab = FindVisible(Graph, Visible, TEXT("Tab"));
			if (!TestNotNull(TEXT("Screen is visible"), Screen) || !TestNotNull(TEXT("Tab is visible"), Tab))
			{
				return;
			}

			const FVector2f ChevronOffset(Prefs.NodeWidth - 12.0f, Prefs.NodeHeight * 0.5f);
			TestTrue(TEXT("The chevron center on a parent hits"),
				CommonUITreeGraph::HitTestChevron(*Screen, Prefs, FVector2f(Screen->X, Screen->Y) + ChevronOffset));
			TestTrue(TEXT("The chevron box has a 10 px reach"),
				CommonUITreeGraph::HitTestChevron(*Screen, Prefs, FVector2f(Screen->X, Screen->Y) + ChevronOffset + FVector2f(9.0f, -9.0f)));
			TestFalse(TEXT("Outside the box misses"),
				CommonUITreeGraph::HitTestChevron(*Screen, Prefs, FVector2f(Screen->X, Screen->Y) + ChevronOffset + FVector2f(11.0f, 0.0f)));
			TestFalse(TEXT("The body of the parent away from the chevron misses"),
				CommonUITreeGraph::HitTestChevron(*Screen, Prefs, FVector2f(Screen->X + 10.0f, Screen->Y + Prefs.NodeHeight * 0.5f)));
			TestFalse(TEXT("The same spot on a leaf misses"),
				CommonUITreeGraph::HitTestChevron(*Tab, Prefs, FVector2f(Tab->X, Tab->Y) + ChevronOffset));
		});
	});

	Describe(TEXT("TreeGraph prefs"), [this]()
	{
		It(TEXT("starts from the documented defaults"), [this]()
		{
			const FCommonUITreeGraphPrefs Prefs;
			TestEqual(TEXT("Orientation"), Prefs.Orientation, ECommonUITreeGraphOrientation::TopDown);
			TestEqual(TEXT("Orientation spelling"), FString(LexToString(Prefs.Orientation)), FString(TEXT("td")));
			TestEqual(TEXT("Node width"), Prefs.NodeWidth, 200.0f);
			TestEqual(TEXT("Node height"), Prefs.NodeHeight, 46.0f);
			TestEqual(TEXT("Level gap"), Prefs.LevelGap, 48.0f);
			TestEqual(TEXT("Sibling gap"), Prefs.SiblingGap, 18.0f);
			TestEqual(TEXT("Root gap"), Prefs.RootGap, 72.0f);
			TestEqual(TEXT("Curve"), Prefs.Curve, 0.55f);
			TestEqual(TEXT("Poll interval"), Prefs.PollMs, 500);
			TestTrue(TEXT("Deactivated nodes shown"), Prefs.bShowDeactivated);
			TestFalse(TEXT("Binding counts hidden"), Prefs.bShowBindings);
			TestFalse(TEXT("Paint layer hidden"), Prefs.bShowLayer);
			TestEqual(TEXT("No depth limit"), Prefs.MaxDepth, 0);
			TestTrue(TEXT("Unmatched nodes dimmed"), Prefs.bDimUnmatched);
			TestTrue(TEXT("Details width within its range"), Prefs.DetailsWidth >= 200.0f && Prefs.DetailsWidth <= 560.0f);
			TestEqual(TEXT("No player selected"), Prefs.ActivePlayer, static_cast<int32>(INDEX_NONE));

			const FCommonUITreeGraphView View;
			TestEqual(TEXT("View offset X"), View.Offset.X, 40.0f);
			TestEqual(TEXT("View offset Y"), View.Offset.Y, 40.0f);
			TestEqual(TEXT("View scale"), View.Scale, 1.0f);
		});

		It(TEXT("clamps out-of-range values to the settings ranges"), [this]()
		{
			FCommonUITreeGraphPrefs High;
			High.NodeWidth = 1000.0f;
			High.NodeHeight = 1000.0f;
			High.LevelGap = 1000.0f;
			High.SiblingGap = 1000.0f;
			High.Curve = 2.0f;
			High.MaxDepth = 100;
			High.PollMs = 99999;
			High.DetailsWidth = 9999.0f;
			High.Clamp();
			TestEqual(TEXT("Node width max"), High.NodeWidth, 420.0f);
			TestEqual(TEXT("Node height max"), High.NodeHeight, 90.0f);
			TestEqual(TEXT("Level gap max"), High.LevelGap, 200.0f);
			TestEqual(TEXT("Sibling gap max"), High.SiblingGap, 120.0f);
			TestEqual(TEXT("Curve max"), High.Curve, 1.0f);
			TestEqual(TEXT("Depth limit max"), High.MaxDepth, 40);
			TestEqual(TEXT("Poll interval max"), High.PollMs, 5000);
			TestEqual(TEXT("Details width max"), High.DetailsWidth, 560.0f);

			FCommonUITreeGraphPrefs Low;
			Low.NodeWidth = 1.0f;
			Low.NodeHeight = 1.0f;
			Low.LevelGap = 0.0f;
			Low.SiblingGap = 0.0f;
			Low.RootGap = -10.0f;
			Low.Curve = -1.0f;
			Low.MaxDepth = -5;
			Low.PollMs = 10;
			Low.DetailsWidth = 10.0f;
			Low.Clamp();
			TestEqual(TEXT("Node width min"), Low.NodeWidth, 120.0f);
			TestEqual(TEXT("Node height min"), Low.NodeHeight, 32.0f);
			TestEqual(TEXT("Level gap min"), Low.LevelGap, 16.0f);
			TestEqual(TEXT("Sibling gap min"), Low.SiblingGap, 4.0f);
			TestEqual(TEXT("Root gap never negative"), Low.RootGap, 0.0f);
			TestEqual(TEXT("Curve min"), Low.Curve, 0.0f);
			TestEqual(TEXT("Depth limit min"), Low.MaxDepth, 0);
			TestEqual(TEXT("Poll interval min"), Low.PollMs, 100);
			TestEqual(TEXT("Details width min"), Low.DetailsWidth, 200.0f);

			FCommonUITreeGraphPrefs InRange;
			InRange.NodeWidth = 300.0f;
			InRange.Curve = 0.25f;
			InRange.Clamp();
			TestEqual(TEXT("In-range width untouched"), InRange.NodeWidth, 300.0f);
			TestEqual(TEXT("In-range curve untouched"), InRange.Curve, 0.25f);
		});

		It(TEXT("round-trips prefs, details width and active player through config"), [this]()
		{
			if (!GConfig)
			{
				AddInfo(TEXT("Skipped: no config cache in this process."));
				return;
			}

			// A scratch section so the test neither reads nor disturbs the user's real settings.
			const FString Section = UniqueName(TEXT("CommonUITreeGraphSpec"));

			FCommonUITreeGraphPrefs Saved;
			Saved.Orientation = ECommonUITreeGraphOrientation::LeftToRight;
			Saved.NodeWidth = 300.0f;
			Saved.NodeHeight = 60.0f;
			Saved.LevelGap = 100.0f;
			Saved.SiblingGap = 30.0f;
			Saved.RootGap = 90.0f;
			Saved.Curve = 0.25f;
			Saved.PollMs = 1000;
			Saved.bShowDeactivated = false;
			Saved.bShowBindings = true;
			Saved.bShowLayer = true;
			Saved.MaxDepth = 3;
			Saved.bDimUnmatched = false;
			Saved.DetailsWidth = 400.0f;
			Saved.ActivePlayer = 1;
			Saved.Save(*Section);

			FCommonUITreeGraphPrefs Loaded;
			Loaded.Load(*Section);
			GConfig->EmptySection(*Section, GEditorPerProjectIni);

			TestEqual(TEXT("Orientation"), Loaded.Orientation, ECommonUITreeGraphOrientation::LeftToRight);
			TestEqual(TEXT("Node width"), Loaded.NodeWidth, 300.0f);
			TestEqual(TEXT("Node height"), Loaded.NodeHeight, 60.0f);
			TestEqual(TEXT("Level gap"), Loaded.LevelGap, 100.0f);
			TestEqual(TEXT("Sibling gap"), Loaded.SiblingGap, 30.0f);
			TestEqual(TEXT("Root gap"), Loaded.RootGap, 90.0f);
			TestEqual(TEXT("Curve"), Loaded.Curve, 0.25f);
			TestEqual(TEXT("Poll interval"), Loaded.PollMs, 1000);
			TestFalse(TEXT("Show deactivated"), Loaded.bShowDeactivated);
			TestTrue(TEXT("Show bindings"), Loaded.bShowBindings);
			TestTrue(TEXT("Show layer"), Loaded.bShowLayer);
			TestEqual(TEXT("Depth limit"), Loaded.MaxDepth, 3);
			TestFalse(TEXT("Dim unmatched"), Loaded.bDimUnmatched);
			TestEqual(TEXT("Details width"), Loaded.DetailsWidth, 400.0f);
			TestEqual(TEXT("Active player"), Loaded.ActivePlayer, 1);

			// Loading a section that no longer exists leaves the defaults alone.
			FCommonUITreeGraphPrefs Untouched;
			Untouched.Load(*Section);
			TestEqual(TEXT("A missing section leaves the defaults"), Untouched.NodeWidth, 200.0f);
			TestEqual(TEXT("A missing section leaves the player unset"), Untouched.ActivePlayer, static_cast<int32>(INDEX_NONE));
		});
	});

	Describe(TEXT("TreeGraph player selection"), [this]()
	{
		It(TEXT("keeps the saved player when the snapshots contain it"), [this]()
		{
			TArray<FCommonUITreeSnapshot> Snapshots;
			Snapshots.AddDefaulted_GetRef().LocalPlayerIndex = 0;
			Snapshots.AddDefaulted_GetRef().LocalPlayerIndex = 1;

			int32 ActivePlayer = 1;
			const FCommonUITreeSnapshot* Picked = CommonUITreeGraph::PickSnapshot(Snapshots, ActivePlayer);
			TestSamePtr(TEXT("The saved player's snapshot is picked"), Picked, static_cast<const FCommonUITreeSnapshot*>(&Snapshots[1]));
			TestEqual(TEXT("The active player is unchanged"), ActivePlayer, 1);
		});

		It(TEXT("falls back to the first snapshot and rewrites the active player when it is gone"), [this]()
		{
			TArray<FCommonUITreeSnapshot> Snapshots;
			Snapshots.AddDefaulted_GetRef().LocalPlayerIndex = 2;
			Snapshots.AddDefaulted_GetRef().LocalPlayerIndex = 3;

			int32 ActivePlayer = 7;
			const FCommonUITreeSnapshot* Picked = CommonUITreeGraph::PickSnapshot(Snapshots, ActivePlayer);
			TestSamePtr(TEXT("The first snapshot is picked"), Picked, static_cast<const FCommonUITreeSnapshot*>(&Snapshots[0]));
			TestEqual(TEXT("The active player follows the pick"), ActivePlayer, 2);

			int32 Unset = INDEX_NONE;
			CommonUITreeGraph::PickSnapshot(Snapshots, Unset);
			TestEqual(TEXT("An unset player is resolved to the first"), Unset, 2);
		});

		It(TEXT("yields nothing for no snapshots"), [this]()
		{
			int32 ActivePlayer = 7;
			const FCommonUITreeSnapshot* Picked = CommonUITreeGraph::PickSnapshot(TArrayView<const FCommonUITreeSnapshot>(), ActivePlayer);
			TestNull(TEXT("Nothing is picked"), Picked);
			TestEqual(TEXT("The active player is left for the next read"), ActivePlayer, 7);
		});
	});

	Describe(TEXT("TreeGraph change tracking"), [this]()
	{
		It(TEXT("stamps a node whose state changed since the last note"), [this]()
		{
			FTreeSnapshotBuilder Builder;
			Builder.Add(0, TEXT("A")).Add(0, TEXT("B"));
			FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(Builder.Snapshot);
			Graph.Nodes[0].State = ECommonUITreeGraphNodeState::Activated;
			Graph.Nodes[1].State = ECommonUITreeGraphNodeState::Activated;

			FCommonUITreeGraphChangeTracker Tracker;
			Tracker.Note(Graph, 0.0);

			Graph.Nodes[0].State = ECommonUITreeGraphNodeState::Leafmost;
			Tracker.Note(Graph, 1.0);

			TestTrue(TEXT("The changed node is fresh"), Tracker.IsFresh(0, 1.5));
			TestFalse(TEXT("The unchanged node is not"), Tracker.IsFresh(1, 1.5));
			TestFalse(TEXT("An index outside the graph is not"), Tracker.IsFresh(2, 1.5));
			TestTrue(TEXT("Something is fresh"), Tracker.HasAnyFresh(1.5));

			Tracker.Reset();
			TestFalse(TEXT("Reset forgets the change"), Tracker.IsFresh(0, 1.5));
			TestFalse(TEXT("Reset leaves nothing fresh"), Tracker.HasAnyFresh(1.5));
		});

		It(TEXT("does not stamp a node seen for the first time"), [this]()
		{
			FTreeSnapshotBuilder Builder;
			Builder.Add(0, TEXT("A"));
			FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(Builder.Snapshot);
			Graph.Nodes[0].State = ECommonUITreeGraphNodeState::Leafmost;

			FCommonUITreeGraphChangeTracker Tracker;
			Tracker.Note(Graph, 5.0);
			TestFalse(TEXT("A first sighting is not a change"), Tracker.IsFresh(0, 5.1));
			TestFalse(TEXT("Nothing is fresh"), Tracker.HasAnyFresh(5.1));
		});

		It(TEXT("forgets nodes that left the tree"), [this]()
		{
			FTreeSnapshotBuilder BothBuilder;
			BothBuilder.Add(0, TEXT("A")).Add(0, TEXT("B"));
			FCommonUITreeGraph Both = CommonUITreeGraph::BuildGraphFromSnapshot(BothBuilder.Snapshot);
			Both.Nodes[0].State = ECommonUITreeGraphNodeState::Activated;
			Both.Nodes[1].State = ECommonUITreeGraphNodeState::Activated;

			FTreeSnapshotBuilder OnlyABuilder;
			OnlyABuilder.Add(0, TEXT("A"));
			FCommonUITreeGraph OnlyA = CommonUITreeGraph::BuildGraphFromSnapshot(OnlyABuilder.Snapshot);
			OnlyA.Nodes[0].State = ECommonUITreeGraphNodeState::Activated;

			FCommonUITreeGraphChangeTracker Tracker;
			Tracker.Note(Both, 0.0);
			Tracker.Note(OnlyA, 1.0);

			// B comes back in a different state than it left with; a tracker that remembered it would
			// stamp it, one that forgot it treats this as a first sighting.
			Both.Nodes[1].State = ECommonUITreeGraphNodeState::Deactivated;
			Tracker.Note(Both, 2.0);
			TestFalse(TEXT("A node that left and returned is a first sighting"), Tracker.IsFresh(1, 2.1));
			TestFalse(TEXT("The node that stayed did not change"), Tracker.IsFresh(0, 2.1));

			// A stamped node that then leaves must not stay fresh under its old key.
			Both.Nodes[1].State = ECommonUITreeGraphNodeState::Activated;
			Tracker.Note(Both, 3.0);
			TestTrue(TEXT("The change is stamped now that the node is known"), Tracker.IsFresh(1, 3.1));
			Tracker.Note(OnlyA, 3.2);
			TestFalse(TEXT("Leaving clears the stamp"), Tracker.HasAnyFresh(3.3));
		});

		It(TEXT("is fresh for 1.4 seconds and not after"), [this]()
		{
			FTreeSnapshotBuilder Builder;
			Builder.Add(0, TEXT("A"));
			FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(Builder.Snapshot);
			Graph.Nodes[0].State = ECommonUITreeGraphNodeState::Activated;

			FCommonUITreeGraphChangeTracker Tracker;
			Tracker.Note(Graph, 0.0);
			Graph.Nodes[0].State = ECommonUITreeGraphNodeState::Leafmost;
			Tracker.Note(Graph, 10.0);

			TestTrue(TEXT("Fresh at the moment of change"), Tracker.IsFresh(0, 10.0));
			TestEqual(TEXT("Full alpha at the moment of change"), Tracker.GetFreshAlpha(0, 10.0), 1.0f);
			TestEqual(TEXT("Half alpha half way through"), Tracker.GetFreshAlpha(0, 10.7), 0.5f, 0.001f);
			TestTrue(TEXT("Fresh just before 1.4 s"), Tracker.IsFresh(0, 11.39));
			TestFalse(TEXT("Not fresh at 1.4 s"), Tracker.IsFresh(0, 11.4));
			TestFalse(TEXT("Not fresh after 1.4 s"), Tracker.IsFresh(0, 12.0));
			TestEqual(TEXT("Zero alpha after 1.4 s"), Tracker.GetFreshAlpha(0, 12.0), 0.0f);
			TestFalse(TEXT("Nothing fresh after 1.4 s"), Tracker.HasAnyFresh(12.0));
		});

		It(TEXT("keeps same-named nodes in different domains apart so unchanging ones never pulse"), [this]()
		{
			FTreeSnapshotBuilder Builder;
			Builder.Domain(TEXT("HUD")).Add(0, TEXT("Shared"));
			Builder.Domain(TEXT("Menu")).Add(0, TEXT("Shared"));
			FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(Builder.Snapshot);
			if (!TestEqual(TEXT("Two nodes"), Graph.Nodes.Num(), 2))
			{
				return;
			}
			Graph.Nodes[0].State = ECommonUITreeGraphNodeState::Activated;
			Graph.Nodes[1].State = ECommonUITreeGraphNodeState::ActivatedOutsideActiveRoot;

			TestEqual(TEXT("The HUD copy is keyed by its domain"), CommonUITreeGraph::MakeNodeKey(Graph, 0), FString(TEXT("HUD:Shared")));
			TestEqual(TEXT("The Menu copy is keyed by its domain"), CommonUITreeGraph::MakeNodeKey(Graph, 1), FString(TEXT("Menu:Shared")));

			// Neither copy changes between the two notes; a tracker keyed by name alone would compare
			// the second copy against the first's state and stamp the shared entry on every poll.
			FCommonUITreeGraphChangeTracker Tracker;
			Tracker.Note(Graph, 0.0);
			Tracker.Note(Graph, 1.0);
			TestFalse(TEXT("The HUD copy is not stamped"), Tracker.IsFresh(0, 1.1));
			TestFalse(TEXT("The Menu copy is not stamped"), Tracker.IsFresh(1, 1.1));
			TestFalse(TEXT("Nothing is fresh"), Tracker.HasAnyFresh(1.1));

			Graph.Nodes[1].State = ECommonUITreeGraphNodeState::Leafmost;
			Tracker.Note(Graph, 2.0);
			TestFalse(TEXT("The copy that kept its state is not stamped"), Tracker.IsFresh(0, 2.1));
			TestTrue(TEXT("The copy that changed is stamped"), Tracker.IsFresh(1, 2.1));
		});

		It(TEXT("keeps same-named nodes in one domain apart by their place in the tree so unchanging ones never pulse"), [this]()
		{
			// Two instances of one user widget under the same domain: same-named roots, each owning a
			// same-named child. Names alone collide both between the roots and between the cousins.
			FTreeSnapshotBuilder Builder;
			Builder.Domain(TEXT("HUD"))
				.Add(0, TEXT("Slot")).Add(1, TEXT("Button"))
				.Add(0, TEXT("Slot")).Add(1, TEXT("Button"));
			FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(Builder.Snapshot);
			if (!TestEqual(TEXT("Four nodes"), Graph.Nodes.Num(), 4))
			{
				return;
			}
			TestEqual(TEXT("First root"), CommonUITreeGraph::MakeNodeKey(Graph, 0), FString(TEXT("HUD:Slot")));
			TestEqual(TEXT("First cousin"), CommonUITreeGraph::MakeNodeKey(Graph, 1), FString(TEXT("HUD:Slot/Button")));
			TestEqual(TEXT("Second root carries its ordinal"), CommonUITreeGraph::MakeNodeKey(Graph, 2), FString(TEXT("HUD:Slot#1")));
			TestEqual(TEXT("Second cousin inherits the ordinal"), CommonUITreeGraph::MakeNodeKey(Graph, 3), FString(TEXT("HUD:Slot#1/Button")));

			Graph.Nodes[0].State = ECommonUITreeGraphNodeState::Activated;
			Graph.Nodes[1].State = ECommonUITreeGraphNodeState::Deactivated;
			Graph.Nodes[2].State = ECommonUITreeGraphNodeState::ActivatedOutsideActiveRoot;
			Graph.Nodes[3].State = ECommonUITreeGraphNodeState::Leafmost;

			FCommonUITreeGraphChangeTracker Tracker;
			Tracker.Note(Graph, 0.0);
			Tracker.Note(Graph, 1.0);
			for (int32 NodeIndex = 0; NodeIndex < Graph.Nodes.Num(); ++NodeIndex)
			{
				TestFalse(FString::Printf(TEXT("Node %d is not stamped while unchanged"), NodeIndex), Tracker.IsFresh(NodeIndex, 1.1));
			}
			TestFalse(TEXT("Nothing is fresh"), Tracker.HasAnyFresh(1.1));

			Graph.Nodes[3].State = ECommonUITreeGraphNodeState::Activated;
			Tracker.Note(Graph, 2.0);
			TestFalse(TEXT("The cousin that kept its state is not stamped"), Tracker.IsFresh(1, 2.1));
			TestTrue(TEXT("The cousin that changed is stamped"), Tracker.IsFresh(3, 2.1));
		});

		It(TEXT("keeps same-named legacy roots apart"), [this]()
		{
			FTreeSnapshotBuilder Builder;
			Builder.Add(0, TEXT("A")).Add(0, TEXT("A"));
			FCommonUITreeGraph Graph = CommonUITreeGraph::BuildGraphFromSnapshot(Builder.Snapshot);
			if (!TestEqual(TEXT("Two nodes"), Graph.Nodes.Num(), 2))
			{
				return;
			}
			TestEqual(TEXT("A lone legacy root keeps its bare name"), CommonUITreeGraph::MakeNodeKey(Graph, 0), FString(TEXT("A")));
			TestEqual(TEXT("The second copy carries its ordinal"), CommonUITreeGraph::MakeNodeKey(Graph, 1), FString(TEXT("A#1")));

			Graph.Nodes[0].State = ECommonUITreeGraphNodeState::Activated;
			Graph.Nodes[1].State = ECommonUITreeGraphNodeState::Deactivated;
			FCommonUITreeGraphChangeTracker Tracker;
			Tracker.Note(Graph, 0.0);
			Tracker.Note(Graph, 1.0);
			TestFalse(TEXT("Nothing is fresh"), Tracker.HasAnyFresh(1.1));
		});
	});

	Describe(TEXT("TreeGraph dump formatter"), [this]()
	{
		It(TEXT("lists every node with state, ring, collapse and dim markers plus the prefs, view and count lines"), [this]()
		{
			FCommonUITreeGraphFocusInput Focus;
			Focus.OwnerName = TEXT("Screen");
			Focus.Caption = TEXT("ConfirmButton (CommonButtonBase)");
			const FCommonUITreeGraph Graph = MakeClassifiedTwoRootGraph(TEXT("Screen"), Focus);

			TSet<FString> Collapsed;
			Collapsed.Add(TEXT("RootMenu/Screen"));
			const FCommonUITreeGraphPrefs Prefs;
			const FCommonUITreeGraphView View;
			FCommonUITreeGraphVisible Visible = CommonUITreeGraph::BuildVisibleNodes(Graph, Prefs, Collapsed);
			CommonUITreeGraph::LayoutTree(Visible, Prefs);

			FCommonUITreeGraphDumpInput Input;
			Input.Graph = &Graph;
			Input.Visible = &Visible;
			Input.Prefs = &Prefs;
			Input.View = &View;
			Input.Collapsed = &Collapsed;
			Input.PlayerIndex = 0;
			Input.InputMode = TEXT("Menu");
			Input.LeafmostName = TEXT("Screen");
			Input.FocusedWidgetName = TEXT("WBP_Screen [ConfirmButton]");
			Input.FocusOwnerName = TEXT("Screen");
			Input.bPolling = true;
			Input.SelectedName = TEXT("Screen");
			Input.FilterText = TEXT("other");

			const TArray<FString> Expected =
			{
				TEXT("CommonUI Tree Graph"),
				TEXT("Player 0  InputMode Menu  Leafmost Screen"),
				TEXT("Focus: WBP_Screen [ConfirmButton] under Screen"),
				TEXT("Polling: on  Tracing: off"),
				TEXT("Prefs: orientation=td nodeWidth=200 nodeHeight=46 levelGap=48 siblingGap=18 curve=0.55 maxDepth=0 pollMs=500 showDeactivated=1 showLayer=0 showBindings=0 dimUnmatched=1"),
				TEXT("View: x=40 y=40 k=1  Selected: Screen  Filter: other"),
				TEXT("Nodes: 6  Roots: 2  Shown: 5"),
				TEXT("RootMenu [Activated] [ACTIVE ROOT] [DIM] layer 1400"),
				TEXT("  Screen [Leafmost] [FOCUSED: ConfirmButton (CommonButtonBase)] [COLLAPSED +1] [DIM] layer 1401 bindings 2"),
				TEXT("    Tab [Deactivated] [DIM] [HIDDEN] layer 1402"),
				TEXT("OtherRoot [ActivatedOutsideActiveRoot] layer 900"),
				TEXT("  OtherChild [ActivatedOutsideActiveRoot] layer 901"),
				TEXT("  Passthrough [Deactivated] [DIM]")
			};

			const TArray<FString> Lines = CommonUITreeGraph::FormatGraphDump(Input);
			if (TestEqual(TEXT("Line count"), Lines.Num(), Expected.Num()))
			{
				for (int32 Index = 0; Index < Expected.Num(); ++Index)
				{
					TestEqual(FString::Printf(TEXT("Line %d"), Index), Lines[Index], Expected[Index]);
				}
			}

			// The error line slots in after the live-state line, and only when there is one.
			Input.Error = TEXT("No PIE session is running. Start PIE, then press Start.");
			Input.bPolling = false;
			const TArray<FString> WithError = CommonUITreeGraph::FormatGraphDump(Input);
			if (TestEqual(TEXT("One extra line with an error"), WithError.Num(), Expected.Num() + 1))
			{
				TestEqual(TEXT("Live state reflects the change"), WithError[3], FString(TEXT("Polling: off  Tracing: off")));
				TestEqual(TEXT("The error follows the live state"), WithError[4], FString(TEXT("Error: No PIE session is running. Start PIE, then press Start.")));
				TestEqual(TEXT("The prefs line is pushed down unchanged"), WithError[5], Expected[4]);
			}

			// Empty optional values print as "none" rather than as blanks that would misalign the fields.
			FCommonUITreeGraphDumpInput Bare;
			const TArray<FString> BareLines = CommonUITreeGraph::FormatGraphDump(Bare);
			if (TestEqual(TEXT("A bare input still prints the header block"), BareLines.Num(), 7))
			{
				TestEqual(TEXT("Missing player and names read as none"), BareLines[1], FString(TEXT("Player -1  InputMode none  Leafmost none")));
				TestEqual(TEXT("Missing focus reads as none"), BareLines[2], FString(TEXT("Focus: none under none")));
				TestEqual(TEXT("No graph counts as empty"), BareLines[6], FString(TEXT("Nodes: 0  Roots: 0  Shown: 0")));
			}
		});
	});

	Describe(TEXT("TreeGraph reader"), [this]()
	{
		It(TEXT("reports no PIE with the tool's message when no session is running"), [this]()
		{
			if (IsPIERunning())
			{
				AddInfo(TEXT("Skipped: a PIE session is running, so the no-session path is unreachable."));
				return;
			}

			TestFalse(TEXT("The reader agrees there is no session"), CommonUITreeGraphReader::IsSessionRunning());

			const FCommonUITreeGraphReadResult Result = CommonUITreeGraphReader::ReadSnapshots();
			TestTrue(TEXT("bNoPIE"), Result.bNoPIE);
			TestEqual(TEXT("No snapshots"), Result.Snapshots.Num(), 0);
			TestEqual(TEXT("Error carries the Start hint"), Result.Error, FString(TEXT("No PIE session is running. Start PIE, then press Start.")));
			TestEqual(TEXT("The exported message matches what the result carries"), FString(CommonUITreeGraphReader::NoPIEMessage), Result.Error);

			FCommonUIInputRoutingState Routing;
			FCommonUIFocusState Focus;
			TestFalse(TEXT("Player extras fail without a session"), CommonUITreeGraphReader::ReadPlayerExtras(0, Routing, Focus));
			TestEqual(TEXT("Routing is left at its default"), Routing.LocalPlayerIndex, static_cast<int32>(INDEX_NONE));
			TestEqual(TEXT("Focus is left at its default"), Focus.LocalPlayerIndex, static_cast<int32>(INDEX_NONE));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
