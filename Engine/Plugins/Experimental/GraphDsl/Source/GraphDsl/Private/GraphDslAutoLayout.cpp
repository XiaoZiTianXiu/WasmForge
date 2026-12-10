// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDslAutoLayout.h"

#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslRefs.h"
#include "GraphDsl/GraphDslLayeredLayout.h"

namespace UE::GraphDsl
{
	namespace
	{
		// :!pos belongs on the wrapped node form, not on the bind itself.
		bool IsBindForm(const FDslForm& Form)
		{
			// Case-sensitive like the planner's classification; 'Bind' is an ordinary name.
			return Form.Kind == EDslFormKind::List && Form.Head().Equals(TEXT("bind"), ESearchCase::CaseSensitive)
				&& Form.Items.Num() >= 3 && Form.Items[1].Kind == EDslFormKind::Symbol
				&& Form.Items[2].Kind == EDslFormKind::List;
		}

		FString BindName(const FDslForm& Form)
		{
			return Form.Items[1].StringValue;
		}

		FDslForm& NodeForm(FDslForm& Bind)
		{
			return Bind.Items[2];
		}

		const FDslForm& NodeForm(const FDslForm& Bind)
		{
			return Bind.Items[2];
		}

		// Keywords name pins or properties, so they cannot form dependency edges.
		void CollectSymbols(const FDslForm& Form, TSet<FString>& OutSymbols)
		{
			if (Form.Kind == EDslFormKind::Symbol)
			{
				if (!Form.IsKeyword())
				{
					OutSymbols.Add(Form.StringValue);
				}
				return;
			}
			for (const FDslForm& Item : Form.Items)
			{
				CollectSymbols(Item, OutSymbols);
			}
		}

		void LayoutBinds(TArray<FDslForm*>& Binds)
		{
			if (Binds.Num() == 0)
			{
				return;
			}

			TMap<FString, int32> NameToIndex;
			for (int32 Index = 0; Index < Binds.Num(); ++Index)
			{
				NameToIndex.Add(BindName(*Binds[Index]), Index);
			}

			// Ignore the node-type head so a type name cannot become a false dependency.
			TArray<TPair<int32, int32>> Edges;
			TSet<int32> Connected;
			for (int32 Index = 0; Index < Binds.Num(); ++Index)
			{
				TSet<FString> Symbols;
				const FDslForm& Node = NodeForm(*Binds[Index]);
				for (int32 ItemIndex = 1; ItemIndex < Node.Items.Num(); ++ItemIndex)
				{
					CollectSymbols(Node.Items[ItemIndex], Symbols);
				}
				const FString Self = BindName(*Binds[Index]);
				for (const FString& Symbol : Symbols)
				{
					if (Symbol != Self)
					{
						if (const int32* RefIndex = NameToIndex.Find(Symbol))
						{
							Edges.Emplace(*RefIndex, Index);
							Connected.Add(*RefIndex);
							Connected.Add(Index);
						}
					}
				}
			}

			// Even malformed :!pos metadata remains authored and must not be overwritten.
			TArray<FLayeredLayoutNode> Nodes;
			Nodes.SetNum(Binds.Num());
			for (int32 Index = 0; Index < Binds.Num(); ++Index)
			{
				FLayeredLayoutNode& Node = Nodes[Index];
				Node.Cluster = 0;
				Node.bBoxedCluster = false;
				Node.bLonely = !Connected.Contains(Index);
				if (const FDslForm* Pos = NodeForm(*Binds[Index]).FindKeywordValue(Meta::PosToken))
				{
					Node.bPinned = true;
					Refs::TryParsePosValue(*Pos, Node.Position); // stays at the origin if malformed
				}
			}

			TArray<FIntPoint> Positions;
			RunLayeredLayout(Nodes, Edges, Positions);

			for (int32 Index = 0; Index < Binds.Num(); ++Index)
			{
				if (Nodes[Index].bPinned)
				{
					continue; // already positioned: leave the authored keyword untouched
				}
				FDslForm& Node = NodeForm(*Binds[Index]);
				Node.Items.Add(FDslForm::MakeSymbol(Meta::PosToken));
				Node.Items.Add(FDslForm::MakeArray({
					FDslForm::MakeInt(Positions[Index].X), FDslForm::MakeInt(Positions[Index].Y) }));
			}
		}
	}

	void InjectAutoLayout(TArray<FDslForm>& Forms)
	{
		TArray<FDslForm*> TopBinds;
		for (FDslForm& Form : Forms)
		{
			if (IsBindForm(Form))
			{
				TopBinds.Add(&Form);
			}
		}
		LayoutBinds(TopBinds);

		// Each container or entry has an independent coordinate space.
		for (FDslForm& Form : Forms)
		{
			if (Form.Kind != EDslFormKind::List || IsBindForm(Form))
			{
				continue;
			}
			TArray<FDslForm*> NestedBinds;
			for (FDslForm& Child : Form.Items)
			{
				if (IsBindForm(Child))
				{
					NestedBinds.Add(&Child);
				}
			}
			LayoutBinds(NestedBinds);
		}
	}
}
