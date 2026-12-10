// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetasoundExampleWeightedSumNode.h"

#include "Internationalization/Text.h"
#include "Math/UnrealMathUtility.h"
#include "MetasoundBuilderInterface.h"
#include "MetasoundDataFactory.h"
#include "MetasoundDataReference.h"
#include "MetasoundExecutableOperator.h"
#include "MetasoundNodeRegistrationMacro.h"
#include "MetasoundOperatorInterface.h"
#include "MetasoundParamHelper.h"
#include "MetasoundPrimitives.h"
#include "MetasoundVariantNodeFacade.h"
#include "MetasoundVertex.h"
#include "MetasoundVertexData.h"


#define LOCTEXT_NAMESPACE "MetasoundExperimentalRuntime"

namespace Metasound::Experimental
{
	namespace ExampleWeightedSumNodePrivate
	{
		DEFINE_METASOUND_PARAM(InputValue,  "Value",       "A value to sum");
		DEFINE_METASOUND_PARAM(InputWeight, "Weight",      "Relative weight for value when doing weighted sum.");
		DEFINE_METASOUND_PARAM(OutputSum,   "WeightedSum", "Weighted sum of all inputs");

		const FLazyName VariantName{"DataType"};
		const FLazyName InputsSubInterfaceName{"Inputs"};

		// Single, non-templated metadata function. Compiled once regardless
		// of how many variants the facade supports — this is the whole point
		// of moving FFactory's dispatch logic into TVariantNodeFacade.
		FNodeClassMetadata CreateExampleWeightedSumNodeMetadata()
		{
			FClassInterface ClassInterface = CreateClassInterface(
				FSubInterfaceDescription
				{
					InputsSubInterfaceName,
					1,    // Min instances
					1000, // Max instances
					2     // Default instances
				},

				FSubInterface{
					InputsSubInterfaceName,

					TInputVariantVertex<bool, int32, float>{
						METASOUND_GET_PARAM_NAME(InputValue),
						VariantName,
						METASOUND_GET_PARAM_METADATA(InputValue),
						false, 2, 3.f
					},
					TInputDataVertex<float>{
						METASOUND_GET_PARAM_NAME(InputWeight),
						METASOUND_GET_PARAM_METADATA(InputWeight),
						1.f
					}
				},

				TOutputVariantVertex<bool, int32, float>{
					METASOUND_GET_PARAM_NAME(OutputSum),
					VariantName,
					METASOUND_GET_PARAM_METADATA(OutputSum)
				}
			);

			return FNodeClassMetadata
			{
				FNodeClassName{ "Experimental", "ConfigurableWeightedSumOperator", "" },
				1, // Major version
				0, // Minor version
				METASOUND_LOCTEXT("ExampleConfigurableWeightedSumNodeName", "Weighted Sum (Example Node)"),
				METASOUND_LOCTEXT("ExampleConfigurableWeightedSumNodeDescription", "A Node which shows how to make a configurable node for yourself using subinterfaces and variant vertices."),
				TEXT("UE"),
				METASOUND_LOCTEXT("ExampleConfigurableWeightedSumPromptIfMissing", "Enable the MetaSoundExperimental Plugin"),
				MoveTemp(ClassInterface),
				{}
			};
		}
	}

	template <typename VariantType>
	class TExampleWeightedSumOperator : public TExecutableOperator<TExampleWeightedSumOperator<VariantType>>
	{
	public:
		TExampleWeightedSumOperator(
			TArray<TDataReadReference<float>> InInputWeights,
			TArray<TDataReadReference<VariantType>> InInputValues,
			TDataWriteReference<VariantType> InOutSum)
		: InputWeights(MoveTemp(InInputWeights))
		, InputValues(MoveTemp(InInputValues))
		, OutSum(MoveTemp(InOutSum))
		{
			check(InputWeights.Num() == InputValues.Num());
			Execute(); // Initialize OutSum.
		}

		// Per-variant factory entry point dispatched to by TVariantNodeFacade.
		// Replaces the hand-rolled FFactory::CreateOperator if/else chain.
		static TUniquePtr<IOperator> CreateOperator(
			const FBuildOperatorParams& InParams,
			FBuildResults& OutResults)
		{
			using namespace ExampleWeightedSumNodePrivate;

			TArray<TDataReadReference<float>> Weights =
				InParams.InputData.GetOrCreateDefaultSubInterfaceDataReadReferences<float>(
					InputsSubInterfaceName,
					METASOUND_GET_PARAM_NAME(InputWeight),
					InParams.OperatorSettings);

			TArray<TDataReadReference<VariantType>> Values =
				InParams.InputData.GetOrCreateDefaultSubInterfaceDataReadReferences<VariantType>(
					InputsSubInterfaceName,
					METASOUND_GET_PARAM_NAME(InputValue),
					InParams.OperatorSettings);

			return MakeUnique<TExampleWeightedSumOperator>(
				MoveTemp(Weights),
				MoveTemp(Values),
				TDataWriteReference<VariantType>::CreateNew());
		}

		virtual void BindInputs(FInputVertexInterfaceData& InOutVertexData) override
		{
			using namespace ExampleWeightedSumNodePrivate;
			InOutVertexData.BindSubInterfaceVertices(InputsSubInterfaceName, METASOUND_GET_PARAM_NAME(InputValue),  InputValues);
			InOutVertexData.BindSubInterfaceVertices(InputsSubInterfaceName, METASOUND_GET_PARAM_NAME(InputWeight), InputWeights);
		}

		virtual void BindOutputs(FOutputVertexInterfaceData& InOutVertexData) override
		{
			using namespace ExampleWeightedSumNodePrivate;
			InOutVertexData.BindVertex(METASOUND_GET_PARAM_NAME(OutputSum), OutSum);
		}

		void Execute()
		{
			const int32 NumInputs = InputWeights.Num();

			if constexpr (std::is_same_v<VariantType, bool>)
			{
				// Special handling for bool: treat true as 1, false as 0.
				// Use float accumulator — sum-of-weights is bounded by NumInputs * max(weight)
				// and won't overflow at this scale.
				float Sum = 0.f;
				for (int32 Index = 0; Index < NumInputs; ++Index)
				{
					if (*InputValues[Index])
					{
						Sum += *InputWeights[Index];
					}
				}

				// Output is true if the sum of "true-weights" is at least 0.5, false otherwise.
				*OutSum = (Sum >= 0.5f);
			}
			else
			{
				float Sum = 0.f;
				for (int32 Index = 0; Index < NumInputs; ++Index)
				{
					Sum += *InputValues[Index] * *InputWeights[Index];
				}

				if constexpr (std::is_same_v<VariantType, int32>)
				{
					// INT32_MAX (2147483647) is not exactly representable in
					// float — it rounds up to 2^31, which then overflows on
					// the float-to-int cast. Use the largest int32 value that
					// IS exactly representable in float as the clamp ceiling.
					constexpr float MaxRepresentable = 2147483520.f;  // INT32_MAX & ~127
					constexpr float MinRepresentable = -2147483648.f; // INT32_MIN, exactly representable
					const float Clamped = FMath::Clamp(Sum, MinRepresentable, MaxRepresentable);
					*OutSum = FMath::RoundToInt32(Clamped);
				}
				else // float
				{
					*OutSum = Sum;
				}
			}
		}

		void Reset(const IOperator::FResetParams& InParams)
		{
			Execute();
		}

	private:
		TArray<TDataReadReference<float>>        InputWeights;
		TArray<TDataReadReference<VariantType>>  InputValues;
		TDataWriteReference<VariantType>         OutSum;
	};

	// Shape B from the variant-node-facade design spec: the facade
	// specialization IS the registered node type. No wrapping class needed.
	// FMetasoundDynamicInterfaceNodeConfiguration is automatically applied
	// because the class interface uses sub-interfaces and variant vertices.
	using FExampleWeightedSumNode = TVariantNodeFacade<
		TExampleWeightedSumOperator,
		FVariantTypes<bool, int32, float>,
		&ExampleWeightedSumNodePrivate::CreateExampleWeightedSumNodeMetadata>;

	METASOUND_REGISTER_NODE(FExampleWeightedSumNode);
}

#undef LOCTEXT_NAMESPACE // MetasoundExperimentalRuntime
