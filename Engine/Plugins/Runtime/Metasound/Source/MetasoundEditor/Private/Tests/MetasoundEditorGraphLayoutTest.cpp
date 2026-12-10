// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "MetasoundBuilderSubsystem.h"
#include "MetasoundEditorGraphLayout.h"
#include "MetasoundEditorGraphLayoutPrivate.h"
#include "MetasoundEditorSubsystem.h"
#include "MetasoundFrontendDocument.h"
#include "MetasoundFrontendDocumentBuilder.h"
#include "NodeTemplates/MetasoundFrontendNodeTemplateInput.h"

namespace Metasound::Editor::GraphLayout::Test
{
	FLayoutNode MakeNode(int32 Height = 120)
	{
		FLayoutNode Node;
		Node.Size = FIntPoint(240, Height);
		return Node;
	}

	void Connect(FLayoutInput& Input, int32 From, int32 FromPin, int32 To, int32 ToPin)
	{
		Input.Edges.Add({ From, FromPin, To, ToPin });
	}

	/**
	 * A hidden graph input feeds two oscillators, a mixer, a tall filter and a stereo panner whose
	 * outputs are stored Right first, the order the source interface declares them.
	 */
	namespace Stereo
	{
		constexpr int32 HiddenInput = 0;
		constexpr int32 OscA = 1;
		constexpr int32 OscB = 2;
		constexpr int32 Mixer = 3;
		constexpr int32 Filter = 4;
		constexpr int32 Panner = 5;
		constexpr int32 OutRight = 6;
		constexpr int32 OutLeft = 7;
	}

	FLayoutInput MakeStereoGraph()
	{
		using namespace Stereo;
		FLayoutInput Input;
		FLayoutNode Hidden = MakeNode();
		Hidden.bDrawn = false;
		Hidden.bInput = true;
		Hidden.Location = FIntPoint(-1000, -1000);
		Input.Nodes.Add(Hidden);
		Input.Nodes.Add(MakeNode());
		Input.Nodes.Add(MakeNode());
		Input.Nodes.Add(MakeNode());
		Input.Nodes.Add(MakeNode(380));
		Input.Nodes.Add(MakeNode());
		for (const TCHAR* OutputName : { TEXT("Out Right"), TEXT("Out Left") })
		{
			FLayoutNode Out = MakeNode(80);
			Out.bOutput = true;
			Out.Name = FName(OutputName);
			Input.Nodes.Add(Out);
		}

		Connect(Input, HiddenInput, 0, OscA, 0);
		Connect(Input, HiddenInput, 0, OscB, 0);
		Connect(Input, OscA, 0, Mixer, 0);
		Connect(Input, OscB, 0, Mixer, 1);
		Connect(Input, Mixer, 0, Filter, 0);
		Connect(Input, Filter, 0, Panner, 0);
		Connect(Input, Panner, 1, OutRight, 0);
		Connect(Input, Panner, 0, OutLeft, 0);
		return Input;
	}

	FIntRect RectOf(const FLayoutInput& Input, const FLayoutResult& Result, int32 Index)
	{
		const FIntPoint* Moved = Result.NodeLocations.Find(Index);
		const FIntPoint At = Moved ? *Moved : Input.Nodes[Index].Location.Get(FIntPoint::ZeroValue);
		return FIntRect(At, At + Input.Nodes[Index].Size);
	}

	bool Overlap(const FIntRect& A, const FIntRect& B)
	{
		return A.Min.X < B.Max.X && B.Min.X < A.Max.X && A.Min.Y < B.Max.Y && B.Min.Y < A.Max.Y;
	}

	bool AnyDrawnOverlap(const FLayoutInput& Input, const FLayoutResult& Result)
	{
		for (int32 A = 0; A < Input.Nodes.Num(); ++A)
		{
			for (int32 B = A + 1; B < Input.Nodes.Num(); ++B)
			{
				if (Input.Nodes[A].bDrawn && Input.Nodes[B].bDrawn
					&& Overlap(RectOf(Input, Result, A), RectOf(Input, Result, B)))
				{
					return true;
				}
			}
		}
		return false;
	}

	// Stores a result back into the snapshot, as writing it to the document would.
	void Apply(FLayoutInput& Input, const FLayoutResult& Result)
	{
		for (const TPair<int32, FIntPoint>& Pair : Result.NodeLocations)
		{
			Input.Nodes[Pair.Key].Location = Pair.Value;
		}
		for (const TPair<int32, FIntRect>& Pair : Result.CommentRects)
		{
			Input.Comments[Pair.Key].Position = Pair.Value.Min;
			Input.Comments[Pair.Key].Size = Pair.Value.Size();
		}
	}

	EMetasoundFrontendClassType TypeOf(const FMetaSoundFrontendDocumentBuilder& DocBuilder, const FMetasoundFrontendNode& Node)
	{
		const FMetasoundFrontendClass* Class = DocBuilder.FindDependency(Node.ClassID);
		return Class ? Class->Metadata.GetType() : EMetasoundFrontendClassType::Invalid;
	}

	bool IsInputTemplate(const FMetaSoundFrontendDocumentBuilder& DocBuilder, const FMetasoundFrontendNode& Node)
	{
		const FMetasoundFrontendClass* Class = DocBuilder.FindDependency(Node.ClassID);
		return Class && Class->Metadata.GetClassName() == Metasound::Frontend::FInputNodeTemplate::ClassName;
	}

	TMap<FGuid, TMap<FGuid, FVector2D>> ReadLocations(const FMetaSoundFrontendDocumentBuilder& DocBuilder)
	{
		TMap<FGuid, TMap<FGuid, FVector2D>> Locations;
		if (const FMetasoundFrontendGraph* Graph = DocBuilder.GetConstDocumentChecked().RootGraph.FindConstGraph(DocBuilder.GetBuildPageID()))
		{
			for (const FMetasoundFrontendNode& Node : Graph->Nodes)
			{
				Locations.Add(Node.GetID(), Node.Style.Display.Locations);
			}
		}
		return Locations;
	}

	UMetaSoundSourceBuilder* MakeStereoSourceBuilder(FName Name)
	{
		FMetaSoundBuilderNodeOutputHandle OnPlayOutput;
		FMetaSoundBuilderNodeInputHandle OnFinishedInput;
		TArray<FMetaSoundBuilderNodeInputHandle> AudioOutInputs;
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		UMetaSoundSourceBuilder* Builder = UMetaSoundBuilderSubsystem::GetChecked().CreateSourceBuilder(
			Name, OnPlayOutput, OnFinishedInput, AudioOutInputs, Result, EMetaSoundOutputAudioFormat::Stereo);
		if (!Builder || Result != EMetaSoundBuilderResult::Succeeded)
		{
			return nullptr;
		}
		Builder->ConnectNodes(OnPlayOutput, OnFinishedInput, Result);
		return Result == EMetaSoundBuilderResult::Succeeded ? Builder : nullptr;
	}

	bool ArrangeAll(UMetaSoundBuilderBase& Builder, int32& OutPositioned)
	{
		const TOptional<TArray<FGuid>> PositionedNodeIDs = LayoutPage(Builder.GetBuilder(), Builder.GetBuilder().GetBuildPageID(), EGraphLayoutMode::ArrangeAll);
		OutPositioned = PositionedNodeIDs.IsSet() ? PositionedNodeIDs->Num() : 0;
		return PositionedNodeIDs.IsSet();
	}

	int32 HighestMajorVersion(const FMetasoundFrontendClassName& ClassName)
	{
		const TOptional<FMetasoundFrontendClass> Class = UMetaSoundEditorSubsystem::GetConstChecked().FindOrRegisterHighestClass(ClassName);
		return Class.IsSet() ? Class->Metadata.GetVersion().Major : 1;
	}
} // namespace Metasound::Editor::GraphLayout::Test

BEGIN_DEFINE_SPEC(
	FMetasoundEditorGraphLayoutSpec,
	TEXT("Audio.Editor.GraphLayout"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FMetasoundEditorGraphLayoutSpec)

void FMetasoundEditorGraphLayoutSpec::Define()
{
	using namespace Metasound::Editor;
	using namespace Metasound::Editor::GraphLayout;
	using namespace Metasound::Editor::GraphLayout::Test;

	Describe(TEXT("ComputeLayout"), [this]()
	{
		It(TEXT("places drawn nodes without overlap, signal flowing right, outputs in pin order"), [this]()
		{
			using namespace Stereo;
			const FLayoutInput Input = MakeStereoGraph();
			const FLayoutResult Result = ComputeLayout(Input);

			TestFalse(TEXT("Hidden input left alone"), Result.NodeLocations.Contains(HiddenInput));
			for (int32 Index = OscA; Index <= OutLeft; ++Index)
			{
				if (!TestTrue(FString::Printf(TEXT("Node %d placed"), Index), Result.NodeLocations.Contains(Index)))
				{
					return;
				}
			}
			TestFalse(TEXT("No drawn nodes overlap"), AnyDrawnOverlap(Input, Result));

			// Left and Right leave the panner from pins 0 and 1, so Left must sit above Right.
			TestTrue(TEXT("Out Left above Out Right"), Result.NodeLocations[OutLeft].Y < Result.NodeLocations[OutRight].Y);
			TestTrue(TEXT("Oscillator left of mixer"), Result.NodeLocations[OscA].X < Result.NodeLocations[Mixer].X);
			TestTrue(TEXT("Filter left of panner"), Result.NodeLocations[Filter].X < Result.NodeLocations[Panner].X);
			TestTrue(TEXT("Panner left of output"), Result.NodeLocations[Panner].X < Result.NodeLocations[OutLeft].X);
		});

		It(TEXT("is deterministic and stable when repeated"), [this]()
		{
			FLayoutInput Input = MakeStereoGraph();
			const FLayoutResult First = ComputeLayout(Input);
			const FLayoutResult Again = ComputeLayout(Input);
			TestTrue(TEXT("Same input, same result"), First.NodeLocations.OrderIndependentCompareEqual(Again.NodeLocations));

			Apply(Input, First);
			const FLayoutResult Second = ComputeLayout(Input);
			TestTrue(TEXT("Laying out a laid-out graph changes nothing"), First.NodeLocations.OrderIndependentCompareEqual(Second.NodeLocations));
		});

		It(TEXT("keeps comment boxes filled and refits them around their members"), [this]()
		{
			using namespace Stereo;
			FLayoutInput Input = MakeStereoGraph();

			// An authored arrangement: sources in one box, the output stage in another, nested in a third.
			const TMap<int32, FIntPoint> Authored = {
				{ OscA, FIntPoint(0, 0) }, { OscB, FIntPoint(0, 300) }, { Mixer, FIntPoint(400, 150) },
				{ Filter, FIntPoint(900, 0) }, { Panner, FIntPoint(1300, 0) },
				{ OutRight, FIntPoint(1700, 200) }, { OutLeft, FIntPoint(1700, 0) } };
			for (const TPair<int32, FIntPoint>& Pair : Authored)
			{
				Input.Nodes[Pair.Key].Location = Pair.Value;
			}
			Input.Comments.Add({ FIntPoint(-50, -80), FIntPoint(800, 600) });   // 0: OscA, OscB, Mixer
			Input.Comments.Add({ FIntPoint(1250, -80), FIntPoint(800, 400) });  // 1: Panner, outputs
			Input.Comments.Add({ FIntPoint(-100, -200), FIntPoint(2300, 900) }); // 2: wraps both, owns Filter

			const FLayoutResult Result = ComputeLayout(Input);
			TestFalse(TEXT("No drawn nodes overlap"), AnyDrawnOverlap(Input, Result));
			if (!TestEqual(TEXT("Every box refit"), Result.CommentRects.Num(), 3))
			{
				return;
			}

			auto Inside = [&Input, &Result](int32 Node, int32 Box)
			{
				const FIntRect Rect = RectOf(Input, Result, Node);
				const FIntRect& Outer = Result.CommentRects[Box];
				return Outer.Min.X <= Rect.Min.X && Outer.Min.Y <= Rect.Min.Y && Outer.Max.X >= Rect.Max.X && Outer.Max.Y >= Rect.Max.Y;
			};
			for (const int32 Node : { OscA, OscB, Mixer })
			{
				TestTrue(FString::Printf(TEXT("Node %d in box 0"), Node), Inside(Node, 0));
				TestFalse(FString::Printf(TEXT("Node %d not in box 1"), Node), Inside(Node, 1));
			}
			for (const int32 Node : { Panner, OutRight, OutLeft })
			{
				TestTrue(FString::Printf(TEXT("Node %d in box 1"), Node), Inside(Node, 1));
				TestFalse(FString::Printf(TEXT("Node %d not in box 0"), Node), Inside(Node, 0));
			}
			TestFalse(TEXT("Filter not in box 0"), Inside(Filter, 0));
			TestFalse(TEXT("Filter not in box 1"), Inside(Filter, 1));
			for (int32 Node = OscA; Node <= OutLeft; ++Node)
			{
				TestTrue(FString::Printf(TEXT("Node %d in box 2"), Node), Inside(Node, 2));
			}
			TestFalse(TEXT("Sibling boxes don't overlap"), Overlap(Result.CommentRects[0], Result.CommentRects[1]));

			// Each box still holds the same members, so laying out the result again changes nothing.
			Apply(Input, Result);
			const FLayoutResult Again = ComputeLayout(Input);
			TestTrue(TEXT("Nodes stable on repeat"), Result.NodeLocations.OrderIndependentCompareEqual(Again.NodeLocations));
			TestTrue(TEXT("Boxes stable on repeat"), Result.CommentRects.OrderIndependentCompareEqual(Again.CommentRects));
		});
	});

	Describe(TEXT("ComputePlacement"), [this]()
	{
		It(TEXT("with nothing placed is the full layout"), [this]()
		{
			const FLayoutInput Input = MakeStereoGraph();
			TestTrue(TEXT("Same as ComputeLayout"), ComputePlacement(Input).NodeLocations.OrderIndependentCompareEqual(ComputeLayout(Input).NodeLocations));
		});

		It(TEXT("with nothing unplaced is empty"), [this]()
		{
			FLayoutInput Input = MakeStereoGraph();
			Apply(Input, ComputeLayout(Input));
			const FLayoutResult Result = ComputePlacement(Input);
			TestTrue(TEXT("No node moves"), Result.NodeLocations.IsEmpty());
			TestTrue(TEXT("No box moves"), Result.CommentRects.IsEmpty());
		});

		It(TEXT("places only unplaced nodes, below everything placed"), [this]()
		{
			using namespace Stereo;
			FLayoutInput Input = MakeStereoGraph();
			Apply(Input, ComputeLayout(Input));

			// A box framing nothing, below the placed nodes: a new node inside it would join it.
			FLayoutComment& EmptyBox = Input.Comments.AddDefaulted_GetRef();
			EmptyBox.Position = FIntPoint(0, 3000);
			EmptyBox.Size = FIntPoint(600, 400);
			const int32 BoxBottom = EmptyBox.Position.Y + EmptyBox.Size.Y;

			const int32 NewSource = Input.Nodes.Add(MakeNode());
			const int32 NewSink = Input.Nodes.Add(MakeNode(200));
			Connect(Input, Panner, 0, NewSource, 0);
			Connect(Input, NewSource, 0, NewSink, 0);

			const FLayoutResult Result = ComputePlacement(Input);
			if (!TestEqual(TEXT("Two nodes placed"), Result.NodeLocations.Num(), 2)
				|| !TestTrue(TEXT("Source placed"), Result.NodeLocations.Contains(NewSource))
				|| !TestTrue(TEXT("Sink placed"), Result.NodeLocations.Contains(NewSink)))
			{
				return;
			}
			TestTrue(TEXT("No box moves"), Result.CommentRects.IsEmpty());
			TestTrue(TEXT("Source left of sink"), RectOf(Input, Result, NewSource).Max.X <= RectOf(Input, Result, NewSink).Min.X);
			for (const int32 NewNode : { NewSource, NewSink })
			{
				TestTrue(FString::Printf(TEXT("Node %d below the box"), NewNode), RectOf(Input, Result, NewNode).Min.Y > BoxBottom);
			}
			TestFalse(TEXT("No drawn nodes overlap"), AnyDrawnOverlap(Input, Result));
		});
	});

	Describe(TEXT("LayoutPage"), [this]()
	{
		It(TEXT("positions every drawn node of a builder graph, inputs included while it has no templates"), [this]()
		{
			UMetaSoundSourceBuilder* Builder = MakeStereoSourceBuilder("MetasoundEditorGraphLayoutTest");
			if (!TestNotNull(TEXT("Builder"), Builder))
			{
				return;
			}
			const FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetConstBuilder();
			const TMap<FGuid, TMap<FGuid, FVector2D>> Before = ReadLocations(DocBuilder);

			int32 Positioned = 0;
			if (!TestTrue(TEXT("Laid out"), ArrangeAll(*Builder, Positioned)) || !TestTrue(TEXT("Some nodes positioned"), Positioned > 0))
			{
				return;
			}
			const TMap<FGuid, TMap<FGuid, FVector2D>> After = ReadLocations(DocBuilder);

			const FMetasoundFrontendGraph* Graph = DocBuilder.GetConstDocumentChecked().RootGraph.FindConstGraph(DocBuilder.GetBuildPageID());
			if (!TestNotNull(TEXT("Build page graph"), Graph))
			{
				return;
			}
			int32 InputsPositioned = 0;
			for (const FMetasoundFrontendNode& Node : Graph->Nodes)
			{
				const TMap<FGuid, FVector2D>& Was = Before.FindChecked(Node.GetID());
				const TMap<FGuid, FVector2D>& Now = After.FindChecked(Node.GetID());
				const EMetasoundFrontendClassType Type = TypeOf(DocBuilder, Node);
				if (Type == EMetasoundFrontendClassType::Variable)
				{
					TestTrue(TEXT("Variable node untouched"), Was.OrderIndependentCompareEqual(Now));
				}
				else
				{
					TestFalse(TEXT("Drawn node positioned"), Now.IsEmpty());
					InputsPositioned += Type == EMetasoundFrontendClassType::Input ? 1 : 0;
				}

				// Display order reorders a node's pins and drops none.
				TArray<const FMetasoundFrontendVertex*> Inputs;
				TArray<const FMetasoundFrontendVertex*> Outputs;
				GetNodeVerticesInDisplayOrder(DocBuilder, Node, DocBuilder.FindDependency(Node.ClassID), DocBuilder.GetBuildPageID(), Inputs, Outputs);
				TestEqual(TEXT("Display order keeps every input"), Inputs.Num(), Node.Interface.Inputs.Num());
				TestEqual(TEXT("Display order keeps every output"), Outputs.Num(), Node.Interface.Outputs.Num());
			}
			TestTrue(TEXT("Input nodes positioned"), InputsPositioned > 0);

			if (!TestTrue(TEXT("Laid out again"), ArrangeAll(*Builder, Positioned)))
			{
				return;
			}
			const TMap<FGuid, TMap<FGuid, FVector2D>> Again = ReadLocations(DocBuilder);
			for (const TPair<FGuid, TMap<FGuid, FVector2D>>& Pair : After)
			{
				TestTrue(TEXT("A second run over its own result changes nothing"), Pair.Value.OrderIndependentCompareEqual(Again.FindChecked(Pair.Key)));
			}
		});

		It(TEXT("lands input templates left of the nodes they feed"), [this]()
		{
			UMetaSoundSourceBuilder* Builder = MakeStereoSourceBuilder("MetasoundEditorGraphLayoutInputTemplateTest");
			if (!TestNotNull(TEXT("Builder"), Builder))
			{
				return;
			}

			// A graph input wired to a node, as a builder leaves it: no input template yet.
			EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
			FMetasoundFrontendLiteral Frequency;
			Frequency.Set(440.0f);
			const FMetaSoundBuilderNodeOutputHandle FrequencyInput = Builder->AddGraphInputNode("Frequency", "Float", Frequency, Result);
			const FMetasoundFrontendClassName SineClass(TEXT("UE"), TEXT("Sine"), TEXT("Audio"));
			const FMetaSoundNodeHandle Sine = Builder->AddNodeByClassName(SineClass, Result, HighestMajorVersion(SineClass));
			const FMetaSoundBuilderNodeInputHandle SineFrequency = Builder->FindNodeInputByName(Sine, "Frequency", Result);
			Builder->ConnectNodes(FrequencyInput, SineFrequency, Result);
			if (!TestTrue(TEXT("Frequency wired to the oscillator"), Result == EMetaSoundBuilderResult::Succeeded))
			{
				return;
			}

			int32 Positioned = 0;
			if (!TestTrue(TEXT("Laid out"), ArrangeAll(*Builder, Positioned)))
			{
				return;
			}

			// The step building an asset runs next (UMetaSoundEditorSubsystem::BuildToAsset): a template per
			// input, where the input node stands.
			Builder->InjectInputTemplateNodes(/*bForceNodeCreation*/ true, Result);
			if (!TestTrue(TEXT("Templates injected"), Result == EMetaSoundBuilderResult::Succeeded))
			{
				return;
			}

			const FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetConstBuilder();
			const FMetasoundFrontendGraph* Graph = DocBuilder.GetConstDocumentChecked().RootGraph.FindConstGraph(DocBuilder.GetBuildPageID());
			if (!TestNotNull(TEXT("Build page graph"), Graph))
			{
				return;
			}
			const TMap<FGuid, TMap<FGuid, FVector2D>> Located = ReadLocations(DocBuilder);
			int32 TemplatesChecked = 0;
			for (const FMetasoundFrontendEdge& Edge : Graph->Edges)
			{
				const FMetasoundFrontendNode* Template = DocBuilder.FindNode(Edge.FromNodeID);
				if (!Template || !IsInputTemplate(DocBuilder, *Template))
				{
					continue;
				}
				const TMap<FGuid, FVector2D>& TemplateAt = Located.FindChecked(Edge.FromNodeID);
				const TMap<FGuid, FVector2D>& ConsumerAt = Located.FindChecked(Edge.ToNodeID);
				if (!TestFalse(TEXT("Template positioned"), TemplateAt.IsEmpty()) || !TestFalse(TEXT("Consumer positioned"), ConsumerAt.IsEmpty()))
				{
					continue;
				}
				const FIntPoint TemplateSize = EstimateNodeSize(DocBuilder, *Template, DocBuilder.FindDependency(Template->ClassID), DocBuilder.GetBuildPageID(), TSet<FGuid>());
				TestTrue(TEXT("Template left of its consumer"),
					TemplateAt.CreateConstIterator()->Value.X + TemplateSize.X <= ConsumerAt.CreateConstIterator()->Value.X);
				++TemplatesChecked;
			}
			// On Play feeding On Finished, and Frequency feeding the oscillator.
			TestTrue(TEXT("Both templates checked"), TemplatesChecked >= 2);

			// With templates standing in for them, the input nodes are left where they are.
			if (!TestTrue(TEXT("Laid out again"), ArrangeAll(*Builder, Positioned)))
			{
				return;
			}
			const TMap<FGuid, TMap<FGuid, FVector2D>> Again = ReadLocations(DocBuilder);
			for (const FMetasoundFrontendNode& Node : Graph->Nodes)
			{
				if (TypeOf(DocBuilder, Node) == EMetasoundFrontendClassType::Input)
				{
					TestTrue(TEXT("Input node left where it is"), Located.FindChecked(Node.GetID()).OrderIndependentCompareEqual(Again.FindChecked(Node.GetID())));
				}
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
