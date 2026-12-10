// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDslAutoLayout.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/GraphDslLayeredLayout.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

namespace AutoLayoutTest
{
	// (bind Name (NodeType arg...)) with no position.
	FDslForm MakeBind(const FString& Name, const FString& NodeType, TArray<FDslForm> NodeArgs = {})
	{
		TArray<FDslForm> NodeItems;
		NodeItems.Add(FDslForm::MakeSymbol(NodeType));
		NodeItems.Append(MoveTemp(NodeArgs));

		return FDslForm::MakeList({
			FDslForm::MakeSymbol(TEXT("bind")),
			FDslForm::MakeSymbol(Name),
			FDslForm::MakeList(MoveTemp(NodeItems)),
		});
	}

	const FDslForm& NodeFormOf(const FDslForm& Bind)
	{
		return Bind.Items[2];
	}
}

BEGIN_DEFINE_SPEC(FGraphDslAutoLayoutSpec, "GraphDsl.AutoLayout", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslAutoLayoutSpec)

void FGraphDslAutoLayoutSpec::Define()
{
	Describe(TEXT("InjectAutoLayout"), [this]()
	{
		It(TEXT("injects :!pos into the node form, not the bind list"), [this]()
		{
			TArray<FDslForm> Forms;
			Forms.Add(AutoLayoutTest::MakeBind(TEXT("A"), TEXT("Source")));

			InjectAutoLayout(Forms);

			// The bind list itself keeps its three items (bind, name, node form) with no :!pos on it.
			TestNull(TEXT("no :!pos on the bind list"), Forms[0].FindKeywordValue(TEXT(":!pos")));
			// The node form carries the injected position.
			const FDslForm& Node = AutoLayoutTest::NodeFormOf(Forms[0]);
			const FDslForm* Pos = Node.FindKeywordValue(TEXT(":!pos"));
			TestNotNull(TEXT(":!pos on the node form"), Pos);
			if (Pos != nullptr)
			{
				TestTrue(TEXT("pos is an [x y] array"), Pos->Kind == EDslFormKind::Array && Pos->Items.Num() == 2);
			}
		});

		It(TEXT("does not create a reference edge from a node type sharing a bind's name"), [this]()
		{
			/** Bind "Add" holds a node of type Add taking a literal. Bind "B" references nothing. The
			 * reference scan skips the node form's head, so "Add" as a node type is not read as a
			 * reference to bind "Add", and both binds land in column 0 (same X). */
			TArray<FDslForm> Forms;
			Forms.Add(AutoLayoutTest::MakeBind(TEXT("Add"), TEXT("Add"), { FDslForm::MakeInt(1) }));
			Forms.Add(AutoLayoutTest::MakeBind(TEXT("B"), TEXT("Sink")));

			InjectAutoLayout(Forms);

			auto ColumnX = [](const FDslForm& Bind) -> int64
			{
				const FDslForm* Pos = Bind.Items[2].FindKeywordValue(TEXT(":!pos"));
				return (Pos != nullptr && Pos->Items.Num() == 2) ? Pos->Items[0].IntValue : -1;
			};
			TestEqual(TEXT("no false self/type edge shifts the column"), ColumnX(Forms[0]), ColumnX(Forms[1]));
		});

		It(TEXT("places a real reference one column to the right of its source"), [this]()
		{
			/** B and C both reference A by name in their node arguments, so their column X must
			 * exceed A's. (Two consumers keep A a global unit: a source feeding exactly one
			 * consumer is absorbed and tucked beneath it in the same column instead.) */
			TArray<FDslForm> Forms;
			Forms.Add(AutoLayoutTest::MakeBind(TEXT("A"), TEXT("Source")));
			Forms.Add(AutoLayoutTest::MakeBind(TEXT("B"), TEXT("Sink"), { FDslForm::MakeSymbol(TEXT("A")) }));
			Forms.Add(AutoLayoutTest::MakeBind(TEXT("C"), TEXT("Sink"), { FDslForm::MakeSymbol(TEXT("A")) }));

			InjectAutoLayout(Forms);

			auto ColumnX = [](const FDslForm& Bind) -> int64
			{
				const FDslForm* Pos = Bind.Items[2].FindKeywordValue(TEXT(":!pos"));
				return (Pos != nullptr && Pos->Items.Num() == 2) ? Pos->Items[0].IntValue : -1;
			};
			TestTrue(TEXT("B is right of A"), ColumnX(Forms[1]) > ColumnX(Forms[0]));
			TestTrue(TEXT("C is right of A"), ColumnX(Forms[2]) > ColumnX(Forms[0]));
		});

		It(TEXT("tucks a dedicated reference's source beneath it in the same column"), [this]()
		{
			/** A feeds only B, so A is absorbed into B's unit and tucked one row beneath it:
			 * same injected column, B on top. */
			TArray<FDslForm> Forms;
			Forms.Add(AutoLayoutTest::MakeBind(TEXT("A"), TEXT("Source")));
			Forms.Add(AutoLayoutTest::MakeBind(TEXT("B"), TEXT("Sink"), { FDslForm::MakeSymbol(TEXT("A")) }));

			InjectAutoLayout(Forms);

			auto PosOf = [](const FDslForm& Bind) -> FIntPoint
			{
				const FDslForm* Pos = Bind.Items[2].FindKeywordValue(TEXT(":!pos"));
				if (Pos == nullptr || Pos->Items.Num() != 2)
				{
					return FIntPoint(-1, -1);
				}
				return FIntPoint((int32)Pos->Items[0].IntValue, (int32)Pos->Items[1].IntValue);
			};
			TestTrue(TEXT("B heads the column"), PosOf(Forms[1]) == FIntPoint(0, 0));
			TestTrue(TEXT("A tucked beneath B"), PosOf(Forms[0]) == FIntPoint(0, LayeredLayout::RowStride));
		});

		It(TEXT("keeps columns bounded when binds form a reference cycle"), [this]()
		{
			/** A -> B -> A: a cycle. The layered layout's SCC condensation lays the cycle out side
			 * by side in document order: A at column 0, B one stride right, anchored at the origin. */
			TArray<FDslForm> Forms;
			Forms.Add(AutoLayoutTest::MakeBind(TEXT("A"), TEXT("N"), { FDslForm::MakeSymbol(TEXT("B")) }));
			Forms.Add(AutoLayoutTest::MakeBind(TEXT("B"), TEXT("N"), { FDslForm::MakeSymbol(TEXT("A")) }));

			InjectAutoLayout(Forms);

			auto PosOf = [](const FDslForm& Bind) -> FIntPoint
			{
				const FDslForm* Pos = Bind.Items[2].FindKeywordValue(TEXT(":!pos"));
				if (Pos == nullptr || Pos->Items.Num() != 2)
				{
					return FIntPoint(-1, -1);
				}
				return FIntPoint((int32)Pos->Items[0].IntValue, (int32)Pos->Items[1].IntValue);
			};
			TestTrue(TEXT("A at the origin"), PosOf(Forms[0]) == FIntPoint(0, 0));
			TestTrue(TEXT("B one stride right"), PosOf(Forms[1]) == FIntPoint(LayeredLayout::ColumnStride, 0));
		});

		It(TEXT("leaves an already-positioned bind untouched"), [this]()
		{
			TArray<FDslForm> Forms;
			Forms.Add(AutoLayoutTest::MakeBind(TEXT("A"), TEXT("Source"), {
				FDslForm::MakeSymbol(TEXT(":!pos")),
				FDslForm::MakeArray({ FDslForm::MakeInt(500), FDslForm::MakeInt(600) }),
			}));

			InjectAutoLayout(Forms);

			const FDslForm* Pos = AutoLayoutTest::NodeFormOf(Forms[0]).FindKeywordValue(TEXT(":!pos"));
			TestNotNull(TEXT("pos kept"), Pos);
			if (Pos != nullptr && Pos->Items.Num() == 2)
			{
				TestEqual(TEXT("X unchanged"), Pos->Items[0].IntValue, (int64)500);
				TestEqual(TEXT("Y unchanged"), Pos->Items[1].IntValue, (int64)600);
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
