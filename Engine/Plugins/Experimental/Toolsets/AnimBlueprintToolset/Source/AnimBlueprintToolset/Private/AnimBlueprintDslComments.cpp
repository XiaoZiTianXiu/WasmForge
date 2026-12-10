// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimBlueprintDslComments.h"

#include "AnimBlueprintDslErrorCodes.h"
#include "AnimBlueprintDslGraphUtil.h"
#include "AnimBlueprintDslProps.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "GraphDsl/DslFormArgs.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslValueForms.h"
#include "GraphDsl/GraphDslLowerKit.h"
#include "Kismet2/BlueprintEditorUtils.h"

namespace UE::GraphDsl::AnimBlueprintDsl
{
	namespace
	{
		constexpr const TCHAR* CommentHead = TEXT("comment");
		constexpr const TCHAR* WidthKey = TEXT("Width");
		constexpr const TCHAR* HeightKey = TEXT("Height");
		constexpr int32 Padding = 50;
		// Large enough for any real box. The geometry is worked out in 64 bits and held to this, so a box size always fits the 32-bit field.
		constexpr int32 MaxBoxSize = 1 << 20;
		constexpr int32 DefaultWidth = 400;
		constexpr int32 DefaultHeight = 200;

		// What the box spells itself with: the text is positional, so the node's own text and geometry are not properties.
		const TSet<FName>& SkippedProperties()
		{
			static const TSet<FName> Skipped = { FName(TEXT("NodeComment")), FName(TEXT("NodeWidth")), FName(TEXT("NodeHeight")) };
			return Skipped;
		}

		Props::FPropertyTarget CommentTarget(UObject* Object)
		{
			Props::FPropertyTarget Target;
			Target.Struct = Object->GetClass();
			Target.Instance = Object;
			Target.Defaults = Object->GetClass()->GetDefaultObject();
			Target.Owner = Object;
			return Target;
		}

		struct FRect
		{
			// 64 bits, because a node may sit anywhere in the 32-bit range and its size is added to its position.
			int64 MinX = 0;
			int64 MinY = 0;
			int64 MaxX = 0;
			int64 MaxY = 0;
		};

		// The size a node is drawn at: what it records, or an estimate for a node no widget has measured.
		FRect RectOf(const UEdGraphNode& Node)
		{
			int32 Width = Node.NodeWidth > 0 ? Node.NodeWidth : static_cast<int32>(UEdGraphSchema_K2::EstimateNodeWidth(&Node));
			int32 Height = Node.NodeHeight > 0 ? Node.NodeHeight : static_cast<int32>(UEdGraphSchema_K2::EstimateNodeHeight(const_cast<UEdGraphNode*>(&Node)));
			if (Node.NodeWidth <= 0 || Node.NodeHeight <= 0)
			{
				// The estimate knows call nodes only; an animation node or a state is as tall as its pins and as wide as its title needs.
				int32 Inputs = 0;
				int32 Outputs = 0;
				for (const UEdGraphPin* Pin : Node.Pins)
				{
					if (!Pin->bHidden)
					{
						++(Pin->Direction == EGPD_Input ? Inputs : Outputs);
					}
				}
				if (Node.NodeWidth <= 0)
				{
					Width = FMath::Max(Width, 240);
				}
				if (Node.NodeHeight <= 0)
				{
					Height = FMath::Max(Height, 56 + 24 * FMath::Max(Inputs, Outputs));
				}
			}
			return FRect{ Node.NodePosX, Node.NodePosY, static_cast<int64>(Node.NodePosX) + Width, static_cast<int64>(Node.NodePosY) + Height };
		}

		bool Encloses(const FRect& Outer, const FRect& Inner)
		{
			return Outer.MinX <= Inner.MinX && Outer.MinY <= Inner.MinY && Outer.MaxX >= Inner.MaxX && Outer.MaxY >= Inner.MaxY;
		}

		TArray<UEdGraphNode_Comment*> SortedBoxes(UEdGraph* Graph)
		{
			TArray<UEdGraphNode_Comment*> Boxes;
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				if (UEdGraphNode_Comment* Box = Cast<UEdGraphNode_Comment>(Node))
				{
					Boxes.Add(Box);
				}
			}
			Boxes.Sort([](const UEdGraphNode_Comment& A, const UEdGraphNode_Comment& B)
			{
				if (A.NodePosY != B.NodePosY)
				{
					return A.NodePosY < B.NodePosY;
				}
				if (A.NodePosX != B.NodePosX)
				{
					return A.NodePosX < B.NodePosX;
				}
				return A.NodeComment < B.NodeComment;
			});
			return Boxes;
		}

		TArray<FString> MembersOf(const UEdGraph* Graph, const UEdGraphNode_Comment& Box, TFunctionRef<FString(const UEdGraphNode*)> NameOf)
		{
			const FRect BoxRect{ Box.NodePosX, Box.NodePosY, static_cast<int64>(Box.NodePosX) + Box.NodeWidth, static_cast<int64>(Box.NodePosY) + Box.NodeHeight };
			TArray<FString> Members;
			for (const UEdGraphNode* Node : Graph->Nodes)
			{
				if (Node == &Box || Node->IsA<UEdGraphNode_Comment>())
				{
					continue;
				}
				const FString Name = NameOf(Node);
				if (!Name.IsEmpty() && Encloses(BoxRect, RectOf(*Node)))
				{
					Members.Add(Name);
				}
			}
			Members.Sort();
			return Members;
		}

		struct FCommentSpec
		{
			const FDslForm* Form = nullptr;
			FString Text;
			TArray<FString> Members;
			TArray<Props::FKeywordPair> Pairs;
			FNodeMeta Meta;
			TOptional<int32> Width;
			TOptional<int32> Height;
			UEdGraphNode_Comment* Box = nullptr;
			bool bCreated = false;
		};

		bool ParseComment(const FDslForm& Form, const FString& Context, FCommentSpec& OutSpec, FDiagnostics& Diagnostics)
		{
			OutSpec.Form = &Form;
			if (Form.Items.Num() < 2 || Form.Items[1].Kind != EDslFormKind::String)
			{
				Diagnostics.Add(ErrorCodes::MalformedForm, EGraphDslErrorKind::BadArgs,
					TEXT("expected (comment \"Text\" Member... :!pos [x y] :`Width` w :`Height` h)."), Context, Form.Line);
				return false;
			}
			OutSpec.Text = Form.Items[1].StringValue;
			bool bOk = true;
			for (int32 Index = 2; Index < Form.Items.Num(); ++Index)
			{
				const FDslForm& Item = Form.Items[Index];
				if (!Item.IsKeyword())
				{
					FString Member;
					if (Forms::TryNameText(Item, Member) && !Member.IsEmpty())
					{
						OutSpec.Members.Add(Member);
					}
					else
					{
						Diagnostics.Add(ErrorCodes::MalformedForm, EGraphDslErrorKind::BadArgs,
							FString::Printf(TEXT("a comment's members are node names, found %s."), *DescribeForm(Item)), Context, Item.Line);
						bOk = false;
					}
					continue;
				}
				if (Index + 1 >= Form.Items.Num())
				{
					Diagnostics.Add(ErrorCodes::MalformedArguments, EGraphDslErrorKind::BadArgs,
						FString::Printf(TEXT("keyword %s has no value."), *Item.StringValue), Context, Item.Line);
					bOk = false;
					continue;
				}
				const FDslForm& Value = Form.Items[Index + 1];
				if (!Item.IsMetaKeyword())
				{
					const FString Key = Item.KeywordBody();
					if (Key.Equals(WidthKey, ESearchCase::IgnoreCase) || Key.Equals(HeightKey, ESearchCase::IgnoreCase))
					{
						if (Value.Kind != EDslFormKind::Int || Value.IntValue < 1 || Value.IntValue > MaxBoxSize)
						{
							Diagnostics.Add(ErrorCodes::MalformedArguments, EGraphDslErrorKind::BadArgs,
								FString::Printf(TEXT(":`%s` is a whole number from 1 to %d, found %s."), *Key, MaxBoxSize, *DescribeForm(Value)), Context, Item.Line);
							bOk = false;
						}
						else if (Key.Equals(WidthKey, ESearchCase::IgnoreCase))
						{
							OutSpec.Width = static_cast<int32>(Value.IntValue);
						}
						else
						{
							OutSpec.Height = static_cast<int32>(Value.IntValue);
						}
					}
					else
					{
						OutSpec.Pairs.Add(Props::FKeywordPair{ Key, &Value, Item.Line });
					}
				}
				++Index;
			}
			// Position comes from :!pos; the box has no note of its own, so a trailing comment is not read.
			static const TArray<FString> Supported = { TEXT("pos") };
			for (int32 Index = 0; Index + 1 < Form.Items.Num(); ++Index)
			{
				const FDslForm& Item = Form.Items[Index];
				if (!Item.IsMetaKeyword())
				{
					continue;
				}
				Meta::FDslMetaValue Value;
				FString Issue;
				switch (Meta::ExtractPair(Item.MetaName(), Form.Items[Index + 1], TConstArrayView<Meta::FDslMetaKeywordDesc>(), Supported, Value, Issue))
				{
				case Meta::EDslMetaExtract::Applied:
					if (Value.Is(Meta::PosToken))
					{
						OutSpec.Meta.bHasPos = true;
						OutSpec.Meta.Pos = Value.Pos;
					}
					break;
				case Meta::EDslMetaExtract::Ignored:
					Diagnostics.Warnings.Add(FString::Printf(TEXT("%s: %s"), *Context, *Issue));
					break;
				case Meta::EDslMetaExtract::Error:
					Diagnostics.Add(ErrorCodes::MalformedMeta, EGraphDslErrorKind::BadArgs, Issue, Context, Item.Line);
					bOk = false;
					break;
				}
				++Index;
			}
			return bOk;
		}

		// Sets the box to enclose its members, with room for the title bar the font makes taller.
		void EncloseMembers(UEdGraphNode_Comment& Box, const TArray<UEdGraphNode*>& Members)
		{
			FRect Bounds{ TNumericLimits<int64>::Max(), TNumericLimits<int64>::Max(), TNumericLimits<int64>::Min(), TNumericLimits<int64>::Min() };
			for (const UEdGraphNode* Member : Members)
			{
				const FRect Rect = RectOf(*Member);
				Bounds.MinX = FMath::Min(Bounds.MinX, Rect.MinX);
				Bounds.MinY = FMath::Min(Bounds.MinY, Rect.MinY);
				Bounds.MaxX = FMath::Max(Bounds.MaxX, Rect.MaxX);
				Bounds.MaxY = FMath::Max(Bounds.MaxY, Rect.MaxY);
			}
			// The font size is an ordinary integer property, so it is held to the range the editor offers before it sizes anything.
			const int64 TitleRoom = FMath::Max<int64>(0, (static_cast<int64>(FMath::Clamp(Box.GetFontSize(), 1, 1000)) - 18) * 2);
			Box.NodePosX = static_cast<int32>(FMath::Clamp<int64>(Bounds.MinX - Padding, TNumericLimits<int32>::Min(), TNumericLimits<int32>::Max()));
			Box.NodePosY = static_cast<int32>(FMath::Clamp<int64>(Bounds.MinY - Padding - TitleRoom, TNumericLimits<int32>::Min(), TNumericLimits<int32>::Max()));
			Box.NodeWidth = static_cast<int32>(FMath::Clamp<int64>((Bounds.MaxX - Bounds.MinX) + Padding * 2, 1, MaxBoxSize));
			Box.NodeHeight = static_cast<int32>(FMath::Clamp<int64>((Bounds.MaxY - Bounds.MinY) + Padding * 2 + TitleRoom, 1, MaxBoxSize));
		}

		UEdGraphNode_Comment* CreateBox(UEdGraph* Graph, const FString& Text)
		{
			UEdGraphNode_Comment* Box = NewObject<UEdGraphNode_Comment>(Graph, NAME_None, RF_Transactional);
			Box->NodeWidth = DefaultWidth;
			Box->NodeHeight = DefaultHeight;
			Box->CreateNewGuid();
			// Placing the node sets its look from the editor's settings; the text is set after it, which would otherwise reset it.
			Box->PostPlacedNewNode();
			Box->AllocateDefaultPins();
			Box->NodeComment = Text;
			// Adding a node records nothing in the transaction, so the graph is recorded here for undo to remove the box.
			Graph->Modify();
			Graph->AddNode(Box, /*bFromUI*/ true, /*bSelectNewNode*/ false);
			return Box;
		}
	}

	bool IsCommentForm(const FDslForm& Form)
	{
		return Form.Kind == EDslFormKind::List && Form.Head() == CommentHead;
	}

	void RaiseComments(UEdGraph* Graph, TFunctionRef<FString(const UEdGraphNode*)> NameOf, TArray<FDslForm>& OutForms, FDiagnostics& Diagnostics)
	{
		for (UEdGraphNode_Comment* Box : SortedBoxes(Graph))
		{
			TArray<FDslForm> Items;
			Items.Add(FDslForm::MakeSymbol(CommentHead));
			Items.Add(FDslForm::MakeString(Box->NodeComment));
			for (const FString& Member : MembersOf(Graph, *Box, NameOf))
			{
				Items.Add(Values::LocalName(Member));
			}
			Meta::AppendPos(Items, FIntPoint(Box->NodePosX, Box->NodePosY));
			Items.Add(Values::KeywordName(WidthKey));
			Items.Add(FDslForm::MakeInt(Box->NodeWidth));
			Items.Add(Values::KeywordName(HeightKey));
			Items.Add(FDslForm::MakeInt(Box->NodeHeight));
			Props::Read(CommentTarget(Box), SkippedProperties(), Items, Diagnostics, FString::Printf(TEXT("%s/comment"), *Graph->GetName()));
			OutForms.Add(FDslForm::MakeList(MoveTemp(Items)));
		}
	}

	bool LowerComments(UEdGraph* Graph, const TArray<const FDslForm*>& Forms, TFunctionRef<UEdGraphNode*(const FString&)> FindMember,
		TFunctionRef<FString(const UEdGraphNode*)> NameOf, FDiagnostics& Diagnostics, const FString& Context)
	{
		TArray<FCommentSpec> Specs;
		Specs.Reserve(Forms.Num());
		for (const FDslForm* Form : Forms)
		{
			FCommentSpec Spec;
			if (ParseComment(*Form, Context, Spec, Diagnostics))
			{
				Specs.Add(MoveTemp(Spec));
			}
		}
		// Members are checked before anything changes, so a text naming a node that is not there leaves the graph as it was.
		TArray<TArray<UEdGraphNode*>> MemberNodes;
		for (const FCommentSpec& Spec : Specs)
		{
			TArray<UEdGraphNode*>& Nodes = MemberNodes.AddDefaulted_GetRef();
			for (const FString& Member : Spec.Members)
			{
				UEdGraphNode* Node = FindMember(Member);
				if (Node == nullptr)
				{
					Diagnostics.Add(ErrorCodes::UnknownReference, EGraphDslErrorKind::BadArgs,
						FString::Printf(TEXT("the comment \"%s\" names '%s', which is not a node of this graph."), *Spec.Text.Left(40), *Member), Context, Spec.Form->Line);
				}
				else
				{
					Nodes.Add(Node);
				}
			}
		}
		if (Diagnostics.HasErrors())
		{
			return false;
		}

		// A box takes the first unclaimed box of the same text.
		TArray<UEdGraphNode_Comment*> Existing = SortedBoxes(Graph);
		TSet<UEdGraphNode_Comment*> Claimed;
		for (FCommentSpec& Spec : Specs)
		{
			for (UEdGraphNode_Comment* Candidate : Existing)
			{
				if (!Claimed.Contains(Candidate) && Candidate->NodeComment == Spec.Text)
				{
					Spec.Box = Candidate;
					Claimed.Add(Candidate);
					break;
				}
			}
		}
		// A box that holds nothing and is not placed has only its text to go by, so a new text takes over a box no text claims: it is the same
		// box, renamed. A box that names members, or a place, is its own.
		for (FCommentSpec& Spec : Specs)
		{
			if (Spec.Box != nullptr || !Spec.Members.IsEmpty() || Spec.Meta.bHasPos)
			{
				continue;
			}
			for (UEdGraphNode_Comment* Candidate : Existing)
			{
				if (!Claimed.Contains(Candidate))
				{
					Spec.Box = Candidate;
					Claimed.Add(Candidate);
					Candidate->Modify();
					Candidate->NodeComment = Spec.Text;
					break;
				}
			}
		}
		for (UEdGraphNode_Comment* Candidate : Existing)
		{
			if (!Claimed.Contains(Candidate))
			{
				DestroyGraphNode(Candidate);
			}
		}

		for (int32 Index = 0; Index < Specs.Num(); ++Index)
		{
			FCommentSpec& Spec = Specs[Index];
			const FString SpecContext = FString::Printf(TEXT("%s/comment \"%s\""), *Context, *Spec.Text.Left(40));
			if (Spec.Box == nullptr)
			{
				Spec.Box = CreateBox(Graph, Spec.Text);
				Spec.bCreated = true;
			}
			Spec.Box->Modify();

			TArray<Props::FKeywordPair> Pairs = Spec.Pairs;
			TArray<FDslForm> Snapshot;
			if (Spec.bCreated)
			{
				// A new box keeps the look the editor gives it unless the text says otherwise: only what the text names is written over it.
				Props::Read(CommentTarget(Spec.Box), SkippedProperties(), Snapshot, Diagnostics, SpecContext);
				for (int32 ItemIndex = 0; ItemIndex + 1 < Snapshot.Num(); ItemIndex += 2)
				{
					const FString Key = Snapshot[ItemIndex].KeywordBody();
					if (!Pairs.ContainsByPredicate([&Key](const Props::FKeywordPair& Pair) { return Pair.Key.Equals(Key, ESearchCase::IgnoreCase); }))
					{
						Pairs.Add(Props::FKeywordPair{ Key, &Snapshot[ItemIndex + 1], 0 });
					}
				}
			}
			TArray<Props::FKeywordPair> Unmatched;
			Props::Write(CommentTarget(Spec.Box), SkippedProperties(), Pairs, Unmatched, Diagnostics, SpecContext);
			for (const Props::FKeywordPair& Pair : Unmatched)
			{
				Diagnostics.Add(ErrorCodes::UnknownProperty, EGraphDslErrorKind::Schema,
					FString::Printf(TEXT("a comment has no property named '%s'."), *Pair.Key), SpecContext, Pair.Line);
			}

			if (Spec.Meta.bHasPos)
			{
				Spec.Box->NodePosX = Spec.Meta.Pos.X;
				Spec.Box->NodePosY = Spec.Meta.Pos.Y;
				if (Spec.Width.IsSet() || Spec.bCreated)
				{
					Spec.Box->NodeWidth = Spec.Width.Get(DefaultWidth);
				}
				if (Spec.Height.IsSet() || Spec.bCreated)
				{
					Spec.Box->NodeHeight = Spec.Height.Get(DefaultHeight);
				}
			}
			else
			{
				if (Spec.Width.IsSet())
				{
					Spec.Box->NodeWidth = Spec.Width.GetValue();
				}
				if (Spec.Height.IsSet())
				{
					Spec.Box->NodeHeight = Spec.Height.GetValue();
				}
				// Without a place the box goes round its members, unless it already holds exactly them.
				if (!MemberNodes[Index].IsEmpty())
				{
					// The members as the graph names them: the text may spell a name in another case or twice.
					TArray<FString> Wanted;
					for (const UEdGraphNode* MemberNode : MemberNodes[Index])
					{
						Wanted.AddUnique(NameOf(MemberNode));
					}
					Wanted.Sort();
					if (Spec.bCreated || MembersOf(Graph, *Spec.Box, NameOf) != Wanted)
					{
						EncloseMembers(*Spec.Box, MemberNodes[Index]);
						// A size the text gave is kept; the box only takes its place from its members.
						if (Spec.Width.IsSet())
						{
							Spec.Box->NodeWidth = Spec.Width.GetValue();
						}
						if (Spec.Height.IsSet())
						{
							Spec.Box->NodeHeight = Spec.Height.GetValue();
						}
					}
				}
			}
		}
		return !Diagnostics.HasErrors();
	}
}
