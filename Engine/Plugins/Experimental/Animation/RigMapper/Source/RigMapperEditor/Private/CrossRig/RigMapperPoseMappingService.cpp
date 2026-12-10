// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperPoseMappingService.h"

#include "RigMapperDefinition.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"
#include "RigMapperUtils.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "RigMapperPoseMappingService"

namespace UE::RigMapper::PoseMapping
{
	static bool Fail(FString& OutError, const FString& Message)
	{
		OutError = Message;
		return false;
	}

	static bool AddName(TSet<FName>& Names, const FString& Name, FString& OutError)
	{
		const FName Key(*Name);
		if (Key.IsNone() || Names.Contains(Key))
		{
			return Fail(OutError, FString::Printf(TEXT("Empty, duplicate or case-ambiguous name: '%s'."), *Name));
		}
		Names.Add(Key);
		return true;
	}

	static bool ValidateSnapshot(const FRigMapperPoseSnapshot& Snapshot, FString& OutError)
	{
		TSet<FName> Names;
		for (const FRigMapperPoseValue& Value : Snapshot.Values)
		{
			if (!AddName(Names, Value.Name, OutError))
			{
				return false;
			}
			if (!FMath::IsFinite(Value.Value))
			{
				return Fail(OutError, FString::Printf(TEXT("Pose value '%s' is not finite."), *Value.Name));
			}
		}
		return true;
	}

	static bool ValidateSide(const FRigMapperAuthoringSide& Side, FString& OutError)
	{
		TSet<FName> Names;
		if (!ValidateSnapshot(Side.Neutral, OutError))
		{
			return false;
		}
		for (const FRigMapperAuthoringChannel& Channel : Side.Channels)
		{
			if (!AddName(Names, Channel.Name, OutError))
			{
				return false;
			}
		}
		return true;
	}

	static bool GatherRecordedChannels(const FRigMapperAuthoringSide& Side, const FRigMapperPoseSnapshot& Snapshot,
		TArray<FString>& OutNames, FString& OutError)
	{
		if (!ValidateSnapshot(Snapshot, OutError))
		{
			return false;
		}
		for (const FRigMapperPoseValue& Value : Snapshot.Values)
		{
			const FRigMapperAuthoringChannel* Channel = Side.Channels.FindByPredicate([&Value](const FRigMapperAuthoringChannel& Candidate)
			{
				return Candidate.Name.Equals(Value.Name, ESearchCase::CaseSensitive);
			});
			if (!Channel || !Side.Neutral.FindValue(Value.Name) || !FMath::IsFinite(Channel->MixerWeight))
			{
				return Fail(OutError, FString::Printf(
					TEXT("Recorded channel '%s' requires an exact known channel, neutral value and finite mix weight."), *Value.Name));
			}
			// Side validation has already rejected case aliases, so AddUnique cannot merge distinct valid names.
			OutNames.AddUnique(Value.Name);
		}
		return !Snapshot.Values.IsEmpty() || Fail(OutError, TEXT("Every example requires selected source and target channels."));
	}

	static FString SampleName(const FRigMapperPoseAuthoringSession& Session, int32 Sample)
	{
		if (Sample == 0)
		{
			return TEXT("neutral");
		}
		return FString::Printf(TEXT("example %d ('%s')"), Sample, *Session.Examples[Sample - 1].Label);
	}

	/** Processor inputs and outputs are floats; graph weights and intermediate coordinates remain doubles. */
	static bool CanonicalizeScalar(double Value, double& OutValue)
	{
		if (!FMath::IsFinite(Value) || FMath::Abs(Value) > static_cast<double>(TNumericLimits<float>::Max()))
		{
			return false;
		}
		OutValue = static_cast<double>(static_cast<float>(Value));
		return true;
	}

	/** Column-scaled Householder QR, deliberately without regularization or a rank-deficient fallback. */
	static bool FitLinear(TArray<TArray<double>> Matrix, TArray<double> Values, int32 InSourceCount, TArray<double>& OutWeights, FString& OutError)
	{
		const int32 Rows = Matrix.Num();
		// With no complete example rows the matrix carries no columns; report the real source count.
		const int32 Columns = Rows ? Matrix[0].Num() : InSourceCount;
		if (!Columns || Rows < Columns || Columns > 32 || Rows > 4096)
		{
			return Fail(OutError, FString::Printf(TEXT("Full rank requires at least one complete example per source: %d rows, %d sources. "
				"Supported limits: 32 sources and 4096 examples."), Rows, Columns));
		}
		TArray<double> Scales;
		Scales.Init(0.0, Columns);
		double ValueScale = 1.0;
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			ValueScale = FMath::Max(ValueScale, FMath::Abs(Values[Row]));
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				Scales[Column] = FMath::Max(Scales[Column], FMath::Abs(Matrix[Row][Column]));
			}
		}
		for (int32 Column = 0; Column < Columns; ++Column)
		{
			if (Scales[Column] == 0.0)
			{
				return Fail(OutError, FString::Printf(TEXT("Rank deficient: source column %d never moves from neutral."), Column + 1));
			}
			for (int32 Row = 0; Row < Rows; ++Row)
			{
				Matrix[Row][Column] /= Scales[Column];
			}
		}
		for (double& Value : Values)
		{
			Value /= ValueScale;
		}
		for (int32 Column = 0; Column < Columns; ++Column)
		{
			double NormSquared = 0.0;
			for (int32 Row = Column; Row < Rows; ++Row)
			{
				NormSquared += FMath::Square(Matrix[Row][Column]);
			}
			const double Norm = FMath::Sqrt(NormSquared);
			if (Norm <= 1.e-8 * FMath::Sqrt(static_cast<double>(Rows)))
			{
				return Fail(OutError, FString::Printf(TEXT("Numerical rank rejected at column %d/%d (scaled QR threshold 1e-8; not a condition estimate). "
					"Capture independent examples or choose Combined Expression."), Column + 1, Columns));
			}
			TArray<double> Reflector;
			Reflector.Init(0.0, Rows);
			for (int32 Row = Column; Row < Rows; ++Row)
			{
				Reflector[Row] = Matrix[Row][Column] / Norm;
			}
			Reflector[Column] += Reflector[Column] >= 0.0 ? 1.0 : -1.0;
			double ReflectorNorm = 0.0;
			for (int32 Row = Column; Row < Rows; ++Row)
			{
				ReflectorNorm += FMath::Square(Reflector[Row]);
			}
			for (int32 Other = Column; Other <= Columns; ++Other)
			{
				double Dot = 0.0;
				for (int32 Row = Column; Row < Rows; ++Row)
				{
					Dot += Reflector[Row] * (Other == Columns ? Values[Row] : Matrix[Row][Other]);
				}
				for (int32 Row = Column; Row < Rows; ++Row)
				{
					double& Entry = Other == Columns ? Values[Row] : Matrix[Row][Other];
					Entry -= Reflector[Row] * (2.0 * Dot / ReflectorNorm);
				}
			}
		}
		OutWeights.Init(0.0, Columns);
		for (int32 Column = Columns - 1; Column >= 0; --Column)
		{
			double Value = Values[Column];
			for (int32 Other = Column + 1; Other < Columns; ++Other)
			{
				Value -= Matrix[Column][Other] * OutWeights[Other];
			}
			OutWeights[Column] = Value / Matrix[Column][Column];
		}
		for (int32 Column = 0; Column < Columns; ++Column)
		{
			OutWeights[Column] *= ValueScale / Scales[Column];
			if (!FMath::IsFinite(OutWeights[Column]))
			{
				return Fail(OutError, TEXT("The fitted coefficients overflow; rescale the authored channels."));
			}
		}
		return true;
	}

	/** Compare changes in output units, not raw coefficients (a tiny weight can drive a large-valued input). */
	static void SimplifyLinearFit(const TArray<TArray<double>>& Rows, const TArray<double>& Values,
		TArray<double>& InOutWeights, double& InOutOffset)
	{
		double OutputScale = 0.0;
		for (const double Value : Values)
		{
			OutputScale = FMath::Max(OutputScale, FMath::Abs(Value));
		}
		const double Tolerance = OutputScale * 1.e-10;
		TArray<double> Weights = InOutWeights;
		for (int32 Column = 0; Column < Weights.Num(); ++Column)
		{
			double InputScale = 0.0;
			for (const TArray<double>& Row : Rows)
			{
				InputScale = FMath::Max(InputScale, FMath::Abs(Row[Column]));
			}
			if (FMath::Abs(Weights[Column]) * InputScale <= Tolerance)
			{
				Weights[Column] = 0.0;
			}
			else if (FMath::Abs(Weights[Column] - 1.0) * InputScale <= Tolerance)
			{
				Weights[Column] = 1.0;
			}
		}
		const double Offset = FMath::Abs(InOutOffset) <= Tolerance ? 0.0 : InOutOffset;
		// Validate the aggregate change on every complete sample, including the neutral. Individually tiny
		// terms may accumulate, and neutral offsets must not disappear merely because deltas still match.
		for (const TArray<double>& Row : Rows)
		{
			double Difference = Offset - InOutOffset;
			for (int32 Column = 0; Column < Weights.Num(); ++Column)
			{
				Difference += (Weights[Column] - InOutWeights[Column]) * Row[Column];
			}
			if (!FMath::IsFinite(Difference) || FMath::Abs(Difference) > Tolerance)
			{
				return;
			}
		}
		InOutWeights = MoveTemp(Weights);
		InOutOffset = Offset;
	}

	/** "Brow raise" -> "Brow_raise"; anything outside ASCII [A-Za-z0-9_] collapses to one '_'. */
	static FString SanitizeMappingToken(const FString& InLabel)
	{
		const auto IsAsciiAlnum = [](const TCHAR Char)
		{
			// FChar::IsAlnum is Unicode-aware for wide TCHAR; node names stay ASCII.
			return (Char >= TCHAR('a') && Char <= TCHAR('z')) || (Char >= TCHAR('A') && Char <= TCHAR('Z'))
				|| (Char >= TCHAR('0') && Char <= TCHAR('9'));
		};
		FString Token;
		Token.Reserve(InLabel.Len());
		bool bSeparator = false;
		for (const TCHAR Char : InLabel)
		{
			if (IsAsciiAlnum(Char))
			{
				if (bSeparator && !Token.IsEmpty())
				{
					Token.AppendChar('_');
				}
				bSeparator = false;
				Token.AppendChar(Char);
			}
			else if (Char == '_' || !Token.IsEmpty())
			{
				bSeparator = true;
			}
		}
		return Token.IsEmpty() ? TEXT("Mapping") : Token;
	}

	/** "sdk:Brow_raise" -> "Brow_raise"; only the RigMapperUtils feature prefixes are stripped. */
	static FString StripFeaturePrefix(const FString& InName)
	{
		for (const TCHAR* Prefix : { TEXT("ws:"), TEXT("sdk:"), TEXT("math:"), TEXT("mul:") })
		{
			FString Stripped = InName;
			if (Stripped.RemoveFromStart(Prefix, ESearchCase::CaseSensitive))
			{
				return Stripped;
			}
		}
		return InName;
	}

	/**
	 * Prefix (from RigMapperUtils) + mapping label + "_From_" + related node.
	 * Related is the previous node, except when this feature drives an output: then it is that
	 * output's name, which is known at emit time and distinguishes sibling SDKs without a _N.
	 * _N remains only the collision fallback.
	 */
	static FString AssignFeatureName(TArray<FString>& InOutOccupied, const FString& InMappingToken,
		const FString& InRelatedNodeName, ERigMapperFeatureType InFeatureType)
	{
		const FString RelatedToken = StripFeaturePrefix(InRelatedNodeName);
		FString Desired = InMappingToken;
		if (!RelatedToken.IsEmpty() && !RelatedToken.Equals(InMappingToken, ESearchCase::CaseSensitive))
		{
			Desired += TEXT("_From_") + RelatedToken;
		}
		const FString Unique = FRigMapperUtils::GenerateUniqueFeatureName(InOutOccupied, Desired, InFeatureType);
		InOutOccupied.Add(Unique);
		return Unique;
	}

	static void GatherFeatures(const FRigMapperFeatureDefinitions& Features, TArray<const FRigMapperFeature*>& OutFeatures)
	{
		for (const FRigMapperWsFeature& Feature : Features.WeightedSums)
		{
			OutFeatures.Add(&Feature);
		}
		for (const FRigMapperSdkFeature& Feature : Features.SDKs)
		{
			OutFeatures.Add(&Feature);
		}
		for (const FRigMapperMathFeature& Feature : Features.MathOps)
		{
			OutFeatures.Add(&Feature);
		}
	}

	static bool ValidateProposal(const FRigMapperPoseMappingProposal& Proposal, FString& OutError)
	{
		if (!Proposal.GroupId.IsValid() || Proposal.Inputs.IsEmpty() || Proposal.Outputs.IsEmpty() || !Proposal.Features.Multiply.IsEmpty())
		{
			return Fail(OutError, TEXT("Proposal requires a valid group, inputs, outputs and supported primitives."));
		}
		TSet<FName> Names;
		TArray<FString> Resolved = Proposal.Inputs;
		for (const FString& Input : Proposal.Inputs)
		{
			if (!AddName(Names, Input, OutError))
			{
				return false;
			}
		}
		TArray<const FRigMapperFeature*> Pending;
		GatherFeatures(Proposal.Features, Pending);
		for (const FRigMapperFeature* Feature : Pending)
		{
			if (!AddName(Names, Feature->Name, OutError))
			{
				return false;
			}
		}
		for (const FRigMapperWsFeature& Feature : Proposal.Features.WeightedSums)
		{
			if (Feature.Inputs.IsEmpty() || Feature.Range.bHasLowerBound || Feature.Range.bHasUpperBound)
			{
				return Fail(OutError, TEXT("Pose weighted sums require inputs and must not clamp."));
			}
			for (const TPair<FString, double>& Input : Feature.Inputs)
			{
				if (Input.Key.IsEmpty() || !FMath::IsFinite(Input.Value))
				{
					return Fail(OutError, TEXT("Invalid weighted input."));
				}
			}
		}
		for (const FRigMapperSdkFeature& Feature : Proposal.Features.SDKs)
		{
			if (Feature.Keys.Num() < 2)
			{
				return Fail(OutError, FString::Printf(
					TEXT("SDK '%s' requires at least two distinct coordinates."), *Feature.Name));
			}
			for (int32 Index = 0; Index < Feature.Keys.Num(); ++Index)
			{
				const FRigMapperSdkKey& Key = Feature.Keys[Index];
				if (!FMath::IsFinite(Key.In) || !FMath::IsFinite(Key.Out) || (Index && Key.In <= Feature.Keys[Index - 1].In))
				{
					return Fail(OutError, TEXT("SDK keys must be finite, sorted and distinct."));
				}
			}
		}
		for (const FRigMapperMathFeature& Feature : Proposal.Features.MathOps)
		{
			if (Feature.Operation != ERigMapperMathOperation::Sum
				|| Feature.Inputs.Num() < FRigMapperMathFeature::GetMinInputCount(Feature.Operation))
			{
				return Fail(OutError, TEXT("Pose MathOp primitives must be valid sums (including constants-only sums)."));
			}
			for (const FRigMapperMathInput& Input : Feature.Inputs)
			{
				if (!FMath::IsFinite(Input.ConstantValue))
				{
					return Fail(OutError, TEXT("Nonfinite MathOp constant."));
				}
			}
		}
		while (!Pending.IsEmpty())
		{
			const int32 Before = Pending.Num();
			for (int32 Index = Pending.Num() - 1; Index >= 0; --Index)
			{
				TArray<FString> Inputs;
				Pending[Index]->GetInputs(Inputs);
				bool bResolved = true;
				for (const FString& Input : Inputs)
				{
					if (Input.IsEmpty() && Pending[Index]->GetFeatureType() == ERigMapperFeatureType::MathOp)
					{
						continue;
					}
					bResolved &= Resolved.ContainsByPredicate([&Input](const FString& Name)
					{
						return Name.Equals(Input, ESearchCase::CaseSensitive);
					});
				}
				if (bResolved)
				{
					Resolved.Add(Pending[Index]->Name);
					Pending.RemoveAt(Index);
				}
			}
			if (Before == Pending.Num())
			{
				return Fail(OutError, TEXT("Proposal has a cycle, missing input or inexact reference."));
			}
		}
		Names.Reset();
		for (const TPair<FString, FString>& Output : Proposal.Outputs)
		{
			if (!AddName(Names, Output.Key, OutError) || !Resolved.ContainsByPredicate([&Output](const FString& Name)
				{
					return Name.Equals(Output.Value, ESearchCase::CaseSensitive);
				}))
			{
				return Fail(OutError, TEXT("Invalid output name or driver."));
			}
		}
		return true;
	}
}

bool FRigMapperPoseMappingService::BuildProposal(const FRigMapperPoseAuthoringSession& InSession,
	FRigMapperPoseMappingProposal& OutProposal, FString& OutError, const TArray<FString>& InExistingFeatureNames)
{
	using namespace UE::RigMapper::PoseMapping;
	OutError.Reset();
	FRigMapperPoseMappingProposal Proposal;
	Proposal.GroupId = InSession.GroupId;
	TArray<FString> Targets;
	if (!ValidateSide(InSession.Source, OutError) || !ValidateSide(InSession.Target, OutError))
	{
		return false;
	}
	if (InSession.Rule != ERigMapperAuthoringRule::Independent && InSession.Rule != ERigMapperAuthoringRule::CombinedExpression)
	{
		return Fail(OutError, TEXT("Unknown authoring rule."));
	}
	if (InSession.Examples.IsEmpty())
	{
		return Fail(OutError, TEXT("Record an example with selected source and target channels before reviewing a mapping."));
	}
	for (const FRigMapperPosePair& Pair : InSession.Examples)
	{
		if (!GatherRecordedChannels(InSession.Source, Pair.Source, Proposal.Inputs, OutError)
			|| !GatherRecordedChannels(InSession.Target, Pair.TargetReference, Targets, OutError))
		{
			return false;
		}
	}
	const FString MappingToken = SanitizeMappingToken(InSession.Label);
	TArray<FString> OccupiedNames = InExistingFeatureNames;
	OccupiedNames.Append(Proposal.Inputs);
	Proposal.Summary = TEXT("Drivers come from channels recorded together with each target, not the current selection.\n");
	Proposal.Summary += TEXT("Source and target samples rounded to processor float precision; graph arithmetic remains double.\n");
	Proposal.Summary += TEXT("Linear cleanup is bounded to 1e-10 of the target sample scale over complete samples, including neutral.\n");
	Proposal.Summary += TEXT("Removed zero-weight links no longer count as available inputs; constant mappings evaluate without inputs.\n");
	for (int32 TargetIndex = 0; TargetIndex < Targets.Num(); ++TargetIndex)
	{
		const FString& Target = Targets[TargetIndex];
		TArray<FString> TargetInputs;
		for (const FRigMapperPosePair& Pair : InSession.Examples)
		{
			if (Pair.TargetReference.FindValue(Target))
			{
				for (const FRigMapperPoseValue& Value : Pair.Source.Values)
				{
					TargetInputs.AddUnique(Value.Name);
				}
			}
		}
		const int32 InputCount = TargetInputs.Num();
		const bool bMixed = InSession.Rule == ERigMapperAuthoringRule::CombinedExpression;
		const bool bLinear = InputCount > 1 && !bMixed;
		TArray<double> MixWeights;
		MixWeights.Init(1.0, InputCount);
		FString MixerName;
		if (bMixed)
		{
			FRigMapperWsFeature Mixer;
			for (int32 Index = 0; Index < InputCount; ++Index)
			{
				for (const FRigMapperAuthoringChannel& Channel : InSession.Source.Channels)
				{
					if (Channel.Name.Equals(TargetInputs[Index], ESearchCase::CaseSensitive))
					{
						MixWeights[Index] = Channel.MixerWeight;
					}
				}
				if (MixWeights[Index] != 0.0)
				{
					Mixer.Inputs.Add(TargetInputs[Index], MixWeights[Index]);
				}
			}
			if (Mixer.Inputs.IsEmpty())
			{
				return Fail(OutError, TEXT("Combined Expression requires at least one nonzero mixing coefficient per target."));
			}
			if (Mixer.Inputs.Num() == 1 && Mixer.Inputs.CreateConstIterator().Value() == 1.0)
			{
				MixerName = Mixer.Inputs.CreateConstIterator().Key();
			}
			else
			{
				const FRigMapperWsFeature* ExistingMixer = Proposal.Features.WeightedSums.FindByPredicate(
					[&Mixer](const FRigMapperWsFeature& Feature)
					{
						return Feature.Inputs.OrderIndependentCompareEqual(Mixer.Inputs);
					});
				if (ExistingMixer)
				{
					MixerName = ExistingMixer->Name;
				}
				else
				{
					MixerName = AssignFeatureName(OccupiedNames, MappingToken, FString(), ERigMapperFeatureType::WeightedSum);
					Mixer.Name = MixerName;
					Proposal.Features.WeightedSums.Add(MoveTemp(Mixer));
				}
			}
			Proposal.Summary += FString::Printf(TEXT("%s: absolute expression coordinates (no implicit normalization).\n"), *Target);
		}
		else if (bLinear)
		{
			Proposal.Summary += FString::Printf(TEXT("%s: full-rank linear delta fit; neutral offset; no clamps or regularization.\n"), *Target);
		}
		else
		{
			Proposal.Summary += FString::Printf(TEXT("%s: piecewise-linear SDK; nonmonotonic keys allowed; endpoint hold.\n"), *Target);
		}
		TArray<TArray<double>> Rows;
		TArray<double> Values;
		TArray<int32> SampleIndices;
		TArray<const FRigMapperPoseSnapshot*> Sources = { &InSession.Source.Neutral };
		TArray<const FRigMapperPoseSnapshot*> References = { &InSession.Target.Neutral };
		for (const FRigMapperPosePair& Pair : InSession.Examples)
		{
			Sources.Add(&Pair.Source);
			References.Add(&Pair.TargetReference);
		}
		for (int32 Sample = 0; Sample < Sources.Num(); ++Sample)
		{
			const FRigMapperPoseValue* TargetValue = References[Sample]->FindValue(Target);
			TArray<double> Row;
			for (const FString& Input : TargetInputs)
			{
				if (const FRigMapperPoseValue* Value = Sources[Sample]->FindValue(Input))
				{
					double RuntimeValue;
					if (!CanonicalizeScalar(Value->Value, RuntimeValue))
					{
						return Fail(OutError, FString::Printf(TEXT("Source '%s' in %s exceeds the finite processor float range."),
							*Input, *SampleName(InSession, Sample)));
					}
					Row.Add(RuntimeValue);
				}
			}
			if (TargetValue && Row.Num() == InputCount)
			{
				double RuntimeTarget;
				if (!CanonicalizeScalar(TargetValue->Value, RuntimeTarget))
				{
					return Fail(OutError, FString::Printf(TEXT("Target '%s' in %s exceeds the finite processor float range."),
						*Target, *SampleName(InSession, Sample)));
				}
				for (int32 Previous = 0; Previous < Rows.Num(); ++Previous)
				{
					if (Rows[Previous] == Row && Values[Previous] != RuntimeTarget)
					{
						return Fail(OutError, FString::Printf(
							TEXT("Target '%s' has contradictory outputs in %s and %s for the same processor-float source vector."),
							*Target, *SampleName(InSession, SampleIndices[Previous]), *SampleName(InSession, Sample)));
					}
				}
				Rows.Add(MoveTemp(Row));
				Values.Add(RuntimeTarget);
				SampleIndices.Add(Sample);
			}
		}
		FString Name;
		if (bLinear)
		{
			TArray<TArray<double>> Deltas;
			TArray<double> TargetDeltas;
			for (int32 Row = 1; Row < Rows.Num(); ++Row)
			{
				TArray<double>& Delta = Deltas.AddDefaulted_GetRef();
				for (int32 Column = 0; Column < InputCount; ++Column)
				{
					const double Value = Rows[Row][Column] - Rows[0][Column];
					if (!FMath::IsFinite(Value))
					{
						return Fail(OutError, TEXT("Source delta overflow."));
					}
					Delta.Add(Value);
				}
				const double Value = Values[Row] - Values[0];
				if (!FMath::IsFinite(Value))
				{
					return Fail(OutError, TEXT("Target delta overflow."));
				}
				TargetDeltas.Add(Value);
			}
			TArray<double> Weights;
			if (!FitLinear(Deltas, TargetDeltas, InputCount, Weights, OutError))
			{
				OutError = Target + TEXT(": ") + OutError;
				return false;
			}
			double Offset = Values[0];
			for (int32 Column = 0; Column < InputCount; ++Column)
			{
				Offset -= Weights[Column] * Rows[0][Column];
			}
			if (!FMath::IsFinite(Offset))
			{
				return Fail(OutError, FString::Printf(TEXT("%s: neutral offset overflow."), *Target));
			}
			SimplifyLinearFit(Rows, Values, Weights, Offset);
			FRigMapperWsFeature WeightedSum;
			for (int32 Column = 0; Column < InputCount; ++Column)
			{
				if (Weights[Column] != 0.0)
				{
					WeightedSum.Inputs.Add(TargetInputs[Column], Weights[Column]);
				}
			}
			if (WeightedSum.Inputs.Num() == 1 && WeightedSum.Inputs.CreateConstIterator().Value() == 1.0)
			{
				Name = WeightedSum.Inputs.CreateConstIterator().Key();
			}
			else if (!WeightedSum.Inputs.IsEmpty())
			{
				Name = AssignFeatureName(OccupiedNames, MappingToken, Target, ERigMapperFeatureType::WeightedSum);
				WeightedSum.Name = Name;
				Proposal.Features.WeightedSums.Add(MoveTemp(WeightedSum));
			}
			if (Name.IsEmpty() || Offset != 0.0)
			{
				FRigMapperMathFeature Sum(AssignFeatureName(OccupiedNames, MappingToken, Target, ERigMapperFeatureType::MathOp));
				Sum.Operation = ERigMapperMathOperation::Sum;
				// Runtime Sum requires two operands. Constants (including explicit zero targets) retain
				// a constants-only sum; ordinary zero-offset mappings need no MathOp at all.
				Sum.Inputs.AddDefaulted_GetRef().NodeName = Name;
				Sum.Inputs.AddDefaulted_GetRef().ConstantValue = Offset;
				Name = Sum.Name;
				Proposal.Features.MathOps.Add(MoveTemp(Sum));
			}
			double MaxResidual = 0.0;
			for (int32 Row = 0; Row < Rows.Num(); ++Row)
			{
				double Residual = Offset - Values[Row];
				for (int32 Column = 0; Column < InputCount; ++Column)
				{
					Residual += Weights[Column] * Rows[Row][Column];
				}
				if (!FMath::IsFinite(Residual))
				{
					return Fail(OutError, TEXT("Fit residual overflow."));
				}
				MaxResidual = FMath::Max(MaxResidual, FMath::Abs(Residual));
			}
			Proposal.Summary += FString::Printf(TEXT("%s = %.9g"), *Target, Offset);
			for (int32 Column = 0; Column < InputCount; ++Column)
			{
				if (Weights[Column] != 0.0)
				{
					Proposal.Summary += FString::Printf(TEXT(" + (%.9g * %s)"), Weights[Column], *TargetInputs[Column]);
				}
			}
			Proposal.Summary += TEXT("\n");
			Proposal.Summary += FString::Printf(TEXT("%s: %d complete examples, rank %d, max training residual %.6g.\n"),
				*Target, Rows.Num() - 1, InputCount, MaxResidual);
		}
		else
		{
			Name = AssignFeatureName(OccupiedNames, MappingToken, Target, ERigMapperFeatureType::SDK);
			FRigMapperSdkFeature Sdk(Name);
			Sdk.Input = bMixed ? MixerName : TargetInputs[0];
			for (int32 Row = 0; Row < Rows.Num(); ++Row)
			{
				FRigMapperSdkKey Key;
				for (int32 Column = 0; Column < InputCount; ++Column)
				{
					Key.In += MixWeights[Column] * Rows[Row][Column];
				}
				Key.Out = Values[Row];
				if (!FMath::IsFinite(Key.In))
				{
					return Fail(OutError, TEXT("Mixed coordinate overflow."));
				}
				for (int32 Previous = 0; Previous < Sdk.Keys.Num(); ++Previous)
				{
					if (Sdk.Keys[Previous].In == Key.In && Sdk.Keys[Previous].Out != Key.Out)
					{
						return Fail(OutError, FString::Printf(
							TEXT("Target '%s' has contradictory outputs in %s and %s at the same input/mix coordinate."),
							*Target, *SampleName(InSession, SampleIndices[Previous]), *SampleName(InSession, SampleIndices[Row])));
					}
				}
				Sdk.Keys.Add(Key);
			}
			Sdk.Keys.Sort([](const FRigMapperSdkKey& Left, const FRigMapperSdkKey& Right)
			{
				return Left.In < Right.In;
			});
			for (int32 Index = Sdk.Keys.Num() - 1; Index > 0; --Index)
			{
				if (Sdk.Keys[Index].In == Sdk.Keys[Index - 1].In)
				{
					Sdk.Keys.RemoveAt(Index);
				}
			}
			if (Sdk.Keys.Num() < 2)
			{
				return Fail(OutError, FString::Printf(
					TEXT("Target '%s' needs at least two distinct input coordinates (got %d). "
					"Record more examples that move this channel, or include it before capturing examples."),
					*Target, Sdk.Keys.Num()));
			}
			Proposal.Summary += FString::Printf(TEXT("%s: %d complete examples, %d distinct keys.\n"), *Target, Rows.Num() - 1, Sdk.Keys.Num());
			for (const FRigMapperSdkKey& Key : Sdk.Keys)
			{
				Proposal.Summary += FString::Printf(TEXT("  %.9g -> %.9g\n"), Key.In, Key.Out);
			}
			Proposal.Features.SDKs.Add(MoveTemp(Sdk));
		}
		Proposal.Outputs.Add(Target, Name);
	}
	if (!ValidateProposal(Proposal, OutError))
	{
		return false;
	}
	OutProposal = MoveTemp(Proposal);
	return true;
}

bool FRigMapperPoseMappingService::ApplyProposal(URigMapperDefinitionEditorGraph* InGraph,
	const FRigMapperPoseMappingProposal& InProposal, bool bReplaceExistingOutputs, FString& OutError)
{
	using namespace UE::RigMapper::PoseMapping;
	OutError.Reset();
	if (!IsInGameThread() || !InGraph || !InGraph->GetDefinition())
	{
		return Fail(OutError, TEXT("Apply requires an initialized graph on the game thread."));
	}
	if (!ValidateProposal(InProposal, OutError))
	{
		return false;
	}
	TMap<FName, URigMapperDefinitionEditorGraphNode*> ExistingFeatures;
	TMap<FName, URigMapperDefinitionEditorGraphNode*> ExistingOutputs;
	for (UEdGraphNode* GraphNode : InGraph->Nodes)
	{
		URigMapperDefinitionEditorGraphNode* Node = Cast<URigMapperDefinitionEditorGraphNode>(GraphNode);
		if (!Node)
		{
			continue;
		}
		const bool bOutput = Node->GetNodeType() == ERigMapperFeatureType::Output || Node->GetNodeType() == ERigMapperFeatureType::NullOutput;
		TMap<FName, URigMapperDefinitionEditorGraphNode*>& Map = bOutput ? ExistingOutputs : ExistingFeatures;
		if (FName(*Node->NodeName).IsNone() || Map.Contains(FName(*Node->NodeName)))
		{
			return Fail(OutError, TEXT("Live graph has empty, duplicate or case-ambiguous names; resolve these before committing."));
		}
		Map.Add(FName(*Node->NodeName), Node);
	}
	TArray<const FRigMapperFeature*> Features;
	GatherFeatures(InProposal.Features, Features);
	for (const FRigMapperFeature* Feature : Features)
	{
		if (ExistingFeatures.Contains(FName(*Feature->Name)))
		{
			return Fail(OutError, FString::Printf(
				TEXT("Node '%s' already exists. Change the mapping name or start a new group."), *Feature->Name));
		}
	}
	for (const FString& Input : InProposal.Inputs)
	{
		if (URigMapperDefinitionEditorGraphNode* const* Existing = ExistingFeatures.Find(FName(*Input)))
		{
			if (!(*Existing)->NodeName.Equals(Input, ESearchCase::CaseSensitive)
				|| (*Existing)->GetNodeType() != ERigMapperFeatureType::Input
				|| !Cast<URigMapperDefinitionEditorGraphNode_Input>(*Existing) || !(*Existing)->GetOutputPin())
			{
				return Fail(OutError, TEXT("A selected input conflicts with a live feature, casing or malformed input node."));
			}
		}
	}
	for (const TPair<FString, FString>& Output : InProposal.Outputs)
	{
		if (URigMapperDefinitionEditorGraphNode* const* Existing = ExistingOutputs.Find(FName(*Output.Key)))
		{
			const TArray<UEdGraphPin*>& Pins = (*Existing)->GetInputPins();
			if (!(*Existing)->NodeName.Equals(Output.Key, ESearchCase::CaseSensitive)
				|| ((*Existing)->GetNodeType() == ERigMapperFeatureType::Output
					&& !Cast<URigMapperDefinitionEditorGraphNode_Output>(*Existing))
				|| ((*Existing)->GetNodeType() == ERigMapperFeatureType::NullOutput
					&& !Cast<URigMapperDefinitionEditorGraphNode_NullOutput>(*Existing))
				|| ((*Existing)->GetNodeType() == ERigMapperFeatureType::Output && Pins.Num() != 1)
				|| ((*Existing)->GetNodeType() == ERigMapperFeatureType::NullOutput && !Pins.IsEmpty()))
			{
				return Fail(OutError, TEXT("An output has ambiguous casing or malformed pins."));
			}
			if (!bReplaceExistingOutputs && ((*Existing)->GetNodeType() == ERigMapperFeatureType::NullOutput || !Pins[0]->LinkedTo.IsEmpty()))
			{
				return Fail(OutError, FString::Printf(TEXT("Output '%s' is occupied. Explicit replacement approval is required."), *Output.Key));
			}
		}
	}

	// Compare validation against the CURRENT graph, not the saved asset. Unrelated incomplete nodes remain authorable.
	URigMapperDefinition* Scratch = NewObject<URigMapperDefinition>(GetTransientPackage());
	InGraph->ApplyToDefinition(Scratch);
	FRigMapperValidationContext Before;
	Scratch->IsDefinitionValid(&Before, false, true);
	for (const FString& Input : InProposal.Inputs)
	{
		Scratch->Inputs.AddUnique(Input);
	}
	Scratch->Features.WeightedSums.Append(InProposal.Features.WeightedSums);
	Scratch->Features.SDKs.Append(InProposal.Features.SDKs);
	Scratch->Features.MathOps.Append(InProposal.Features.MathOps);
	for (const TPair<FString, FString>& Output : InProposal.Outputs)
	{
		Scratch->NullOutputs.Remove(Output.Key);
		Scratch->Outputs.Add(Output.Key, Output.Value);
	}
	FRigMapperValidationContext After;
	Scratch->IsDefinitionValid(&After, false, true);
	TMap<FString, int32> RemainingBeforeErrors;
	for (const FRigMapperValidationMessage& Message : Before.Messages)
	{
		if (Message.Severity == ERigMapperValidationSeverity::Error)
		{
			RemainingBeforeErrors.FindOrAdd(Message.Message)++;
		}
	}
	for (const FRigMapperValidationMessage& Message : After.Messages)
	{
		if (Message.Severity != ERigMapperValidationSeverity::Error)
		{
			continue;
		}
		int32& Remaining = RemainingBeforeErrors.FindOrAdd(Message.Message);
		if (Remaining <= 0)
		{
			return Fail(OutError, Message.Message);
		}
		--Remaining;
	}

	TArray<URigMapperDefinitionEditorGraphNode*> NewNodes;
	TArray<TPair<UEdGraphPin*, UEdGraphPin*>> Links;
	TArray<URigMapperDefinitionEditorGraphNode*> ReplacedNullOutputs;
	const FVector2D Start = InGraph->GetNextNodeSlotPosition(ERigMapperFeatureType::Output);
	const TFunction<URigMapperDefinitionEditorGraphNode*(const FString&, ERigMapperFeatureType, UClass*)> StageNode =
		[InGraph, &NewNodes, Start](const FString& Name, ERigMapperFeatureType Type, UClass* Class)
	{
		URigMapperDefinitionEditorGraphNode* Node = NewObject<URigMapperDefinitionEditorGraphNode>(InGraph, Class, NAME_None, RF_Transactional);
		Node->CreateNewGuid();
		Node->SetupNode(Name, Type);
		Node->NodePosX = static_cast<int32>(Start.X);
		Node->NodePosY = static_cast<int32>(Start.Y) + NewNodes.Num() * 160;
		if (Type != ERigMapperFeatureType::Output)
		{
			Node->CreateOutputPin();
		}
		NewNodes.Add(Node);
		return Node;
	};
	for (const FString& Input : InProposal.Inputs)
	{
		if (!ExistingFeatures.Contains(FName(*Input)))
		{
			ExistingFeatures.Add(FName(*Input), StageNode(Input, ERigMapperFeatureType::Input,
				URigMapperDefinitionEditorGraphNode_Input::StaticClass()));
		}
	}
	for (const FRigMapperFeature* Feature : Features)
	{
		UClass* Class = Feature->GetFeatureType() == ERigMapperFeatureType::WeightedSum
			? URigMapperDefinitionEditorGraphNode_WeightedSum::StaticClass()
			: Feature->GetFeatureType() == ERigMapperFeatureType::SDK
			? URigMapperDefinitionEditorGraphNode_SDK::StaticClass() : URigMapperDefinitionEditorGraphNode_MathOp::StaticClass();
		URigMapperDefinitionEditorGraphNode* Node = StageNode(Feature->Name, Feature->GetFeatureType(), Class);
		Node->LoadFromFeature(Feature);
		ExistingFeatures.Add(FName(*Feature->Name), Node);
	}
	for (const FRigMapperFeature* Feature : Features)
	{
		URigMapperDefinitionEditorGraphNode* Node = ExistingFeatures.FindChecked(FName(*Feature->Name));
		TArray<FString> Inputs;
		if (const URigMapperDefinitionEditorGraphNode_MathOp* Math = Cast<URigMapperDefinitionEditorGraphNode_MathOp>(Node))
		{
			for (const FRigMapperMathInput& Input : Math->Inputs)
			{
				Inputs.Add(Input.NodeName);
			}
		}
		else
		{
			Feature->GetInputs(Inputs);
		}
		for (const FString& Input : Inputs)
		{
			UEdGraphPin* Pin = Node->CreateInputPin();
			if (!Input.IsEmpty())
			{
				Links.Emplace(ExistingFeatures.FindChecked(FName(*Input))->GetOutputPin(), Pin);
			}
		}
	}
	for (const TPair<FString, FString>& Output : InProposal.Outputs)
	{
		URigMapperDefinitionEditorGraphNode* Node = ExistingOutputs.FindRef(FName(*Output.Key));
		if (!Node || Node->GetNodeType() == ERigMapperFeatureType::NullOutput)
		{
			URigMapperDefinitionEditorGraphNode* Previous = Node;
			Node = StageNode(Output.Key, ERigMapperFeatureType::Output, URigMapperDefinitionEditorGraphNode_Output::StaticClass());
			Node->CreateInputPin();
			if (Previous)
			{
				Node->NodePosX = Previous->NodePosX;
				Node->NodePosY = Previous->NodePosY;
				ReplacedNullOutputs.Add(Previous);
			}
		}
		Links.Emplace(ExistingFeatures.FindChecked(FName(*Output.Value))->GetOutputPin(), Node->GetInputPins()[0]);
	}
	// No fallible checks remain. Pin links serialize with their owning nodes; Modify both ends, including former drivers.
	{
		FScopedTransaction Transaction(LOCTEXT("ApplyPoseMapping", "Apply Pose Mapping"));
		InGraph->Modify();
		for (URigMapperDefinitionEditorGraphNode* Node : NewNodes)
		{
			Node->Modify();
		}
		for (const TPair<UEdGraphPin*, UEdGraphPin*>& Link : Links)
		{
			Link.Key->GetOwningNode()->Modify();
			Link.Value->GetOwningNode()->Modify();
			for (UEdGraphPin* Previous : Link.Value->LinkedTo)
			{
				Previous->GetOwningNode()->Modify();
			}
		}
		for (URigMapperDefinitionEditorGraphNode* Node : ReplacedNullOutputs)
		{
			Node->Modify();
			InGraph->Nodes.Remove(Node);
		}
		for (URigMapperDefinitionEditorGraphNode* Node : NewNodes)
		{
			InGraph->Nodes.Add(Node);
		}
		for (const TPair<UEdGraphPin*, UEdGraphPin*>& Link : Links)
		{
			Link.Value->BreakAllPinLinks();
			Link.Key->MakeLinkTo(Link.Value);
		}
		for (URigMapperDefinitionEditorGraphNode* Node : NewNodes)
		{
			Node->UpdateNodeFields();
		}
		InGraph->RebuildNodeMaps();
		InGraph->MarkPackageDirty();
	}
	InGraph->MarkDefinitionOutOfSync();
	InGraph->NotifyGraphChanged();
	InGraph->OnGraphStructureUpdated.Broadcast();
	// Same deferred LTR layout as JSON import: LayoutNodes needs measured widget sizes, which exist
	// a frame after the graph change (SRigMapperDefinitionGraphEditor::Tick).
	InGraph->RequestRefreshLayout(true);
	return true;
}

#undef LOCTEXT_NAMESPACE
