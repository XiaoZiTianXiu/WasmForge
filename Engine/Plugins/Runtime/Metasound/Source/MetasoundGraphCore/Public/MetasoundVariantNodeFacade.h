// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Concepts/DerivedFrom.h"
#include "Concepts/SameAs.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "MetasoundBasicNode.h"
#include "MetasoundBuilderInterface.h"
#include "MetasoundDataFactory.h"
#include "MetasoundNodeInterface.h"
#include "MetasoundOperatorInterface.h"
#include "MetasoundVertex.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/NameTypes.h"

#define UE_API METASOUNDGRAPHCORE_API

// TVariantNodeFacade collapses N data-type-templated registrations of the same
// node into one registered node that dispatches at operator-creation time. The
// alternative — FNodeFacade — handles only the "one node = one operator type"
// case; this facade handles "one node = N operator types, picked from the
// variant vertex's bound data type."
//
// Authoring shape:
//
//   template <typename T>
//   class TFooOperator : public TExecutableOperator<TFooOperator<T>>
//   {
//   public:
//       static TUniquePtr<IOperator> CreateOperator(
//           const FBuildOperatorParams&, FBuildResults&);
//       // ...BindInputs, BindOutputs, Execute, Reset
//   };
//
//   FNodeClassMetadata CreateFooNodeMetadata();   // non-templated, free function
//
//   using FFooNode = TVariantNodeFacade<TFooOperator,
//                                       FVariantTypes<int32, float, bool>,
//                                       &CreateFooNodeMetadata>;
//   METASOUND_REGISTER_NODE(FFooNode);

namespace Metasound
{
	/** Carrier type for the list of supported variant data types. Separate
	 *  from TVariantNodeFacade's other template parameters so internal helpers
	 *  can iterate it independently and so the variant list reads prominently
	 *  at the use site. */
	template <typename... Ts>
	struct FVariantTypes
	{
		static constexpr int32 Num = sizeof...(Ts);
		static_assert(Num > 0, "FVariantTypes requires at least one type.");
	};

	/** C++20 concept describing the contract every TOp<T> must satisfy.
	 *  When a node author adds a variant T to FVariantTypes<...> without
	 *  specializing / implementing TOp<T> appropriately, the compiler error
	 *  names this concept and the specific clause that failed.
	 *
	 *  Uses UE::CDerivedFrom / UE::CSameAs rather than std::derived_from /
	 *  std::same_as because the <concepts> standard header isn't available
	 *  on every platform (PS4, in particular). */
	template <typename TOperatorType>
	concept CMetasoundVariantOperator =
		UE::CDerivedFrom<TOperatorType, IOperator> &&
		requires(const FBuildOperatorParams& InParams, FBuildResults& OutResults)
		{
			{ TOperatorType::CreateOperator(InParams, OutResults) }
				-> UE::CSameAs<TUniquePtr<IOperator>>;
		};

	namespace VariantNodeFacadePrivate
	{
		/** Resolved location of a variant vertex on the class interface.
		 *  Computed once at FFactory construction and reused on every
		 *  CreateOperator call.
		 *
		 *  Invariant: VertexName is the canonical class-interface vertex
		 *  name. 
		 */
		struct FVariantVertexLocation
		{
			FName VertexName;
			bool bIsInput = true;
			bool bIsValid = false;
		};

		/** Walk the class interface to find the first vertex tagged with
		 *  the first declared variant. Returns its name + direction so the
		 *  factory can look the bound type up directly on later instances
		 *  without re-walking. */
		UE_API FVariantVertexLocation FindFirstVariantVertex(const FClassInterface& InClassInterface);

		/** Read the bound data type of the variant vertex on an instance's
		 *  vertex interface using the pre-resolved location. Returns NAME_None
		 *  when the variant has not been assigned a concrete type yet */
		UE_API FName ReadInstanceVariantType(
			const FVariantVertexLocation& Location,
			const FVertexInterface& InInstanceInterface);

		/** Non-templated logging helpers. Format strings and FString
		 *  allocations live here (one copy each) rather than per facade
		 *  specialization (one copy per (TOp, VariantTypes, MetadataFn) triple). */
		UE_API void LogUnboundVariantFallback(const FNodeClassMetadata& InMetadata, FName InFallbackType);
		UE_API void LogVariantTypeNotInList(const FNodeClassMetadata& InMetadata, FName InChosenType);

#if DO_CHECK
		/** Non-templated body of the runtime cross-check. The templated
		 *  wrapper collects FNames; this function does the comparison and
		 *  message emission. Keeps the format strings and ensureMsgf calls
		 *  out of every facade specialization. */
		UE_API void EnsureVariantTypesMatchClassInterfaceImpl(
			const FNodeClassMetadata& InMetadata,
			TArrayView<const FName> InTemplateTypes);

		/** Templated wrapper. The body's only per-T work is collecting
		 *  GetMetasoundDataTypeName<Ts>() into a small array — everything
		 *  else is non-templated. */
		template <typename... Ts>
		inline void EnsureVariantTypesMatchClassInterface(
			const FNodeClassMetadata& InMetadata,
			FVariantTypes<Ts...>)
		{
			TArray<FName, TInlineAllocator<8>> TemplateTypes;
			(TemplateTypes.Add(GetMetasoundDataTypeName<Ts>()), ...);
			EnsureVariantTypesMatchClassInterfaceImpl(InMetadata, TemplateTypes);
		}
#endif // DO_CHECK
	} // namespace VariantNodeFacadePrivate

	/** Facade for a node whose operator is templated on a single variant data
	 *  type. Replaces the per-data-type registrations of the older templated-
	 *  registration style with one registered node that resolves T at operator-
	 *  creation time from the variant vertex's bound DataTypeName.
	 *
	 *  Template parameters:
	 *   - TOp           : class template of one type parameter — the operator.
	 *                     Must satisfy CMetasoundVariantOperator for every T
	 *                     in VariantTypes. Enforced by static_assert.
	 *   - VariantTypes  : FVariantTypes<...> of the supported data types. Order
	 *                     defines the default: the first listed type is used
	 *                     when the node instance has no variant chosen yet.
	 *   - MetadataFn    : pointer to the non-templated free function that
	 *                     produces the node's FNodeClassMetadata. Compiled
	 *                     once regardless of how many variants are in
	 *                     VariantTypes. */
	template <template <typename> class TOp,
	          typename VariantTypes,
	          auto MetadataFn>
	class TVariantNodeFacade : public FBasicNode
	{
		template <typename... Ts>
		static constexpr bool AllOperatorsSatisfyConcept(FVariantTypes<Ts...>)
		{
			return (CMetasoundVariantOperator<TOp<Ts>> && ...);
		}
		static_assert(
			AllOperatorsSatisfyConcept(VariantTypes{}),
			"TOp<T> must satisfy CMetasoundVariantOperator for every T in FVariantTypes. "
			"Check that each TOp<T> derives from IOperator and provides "
			"static TUniquePtr<IOperator> CreateOperator(const FBuildOperatorParams&, FBuildResults&).");

		class FFactory : public IOperatorFactory
		{
		public:
			explicit FFactory(const FClassInterface& InClassInterface)
			: VariantVertex(VariantNodeFacadePrivate::FindFirstVariantVertex(InClassInterface))
			{
			}

			virtual TUniquePtr<IOperator> CreateOperator(
				const FBuildOperatorParams& InParams,
				FBuildResults& OutResults) override
			{
				FName ChosenType = VariantNodeFacadePrivate::ReadInstanceVariantType(
					VariantVertex, InParams.Node.GetVertexInterface());

				if (ChosenType.IsNone())
				{
					ChosenType = GetFirstDeclaredTypeName(VariantTypes{});
					VariantNodeFacadePrivate::LogUnboundVariantFallback(InParams.Node.GetMetadata(), ChosenType);
				}

				return CreateOperatorForVariantType(ChosenType, InParams, OutResults, VariantTypes{});
			}

		private:
			template <typename First, typename... Rest>
			static FName GetFirstDeclaredTypeName(FVariantTypes<First, Rest...>)
			{
				return GetMetasoundDataTypeName<First>();
			}

			template <typename... Ts>
			static TUniquePtr<IOperator> CreateOperatorForVariantType(
				FName ChosenType,
				const FBuildOperatorParams& InParams,
				FBuildResults& OutResults,
				FVariantTypes<Ts...>)
			{
				TUniquePtr<IOperator> Result;

				auto TryCreate = [&]<typename T>() -> bool
				{
					if (Result)
					{
						return true;
					}
					if (GetMetasoundDataTypeName<T>() == ChosenType)
					{
						Result = TOp<T>::CreateOperator(InParams, OutResults);
						return true;
					}
					return false;
				};
				(TryCreate.template operator()<Ts>() || ...);

				if (!Result)
				{
					VariantNodeFacadePrivate::LogVariantTypeNotInList(InParams.Node.GetMetadata(), ChosenType);
				}
				return Result;
			}

			VariantNodeFacadePrivate::FVariantVertexLocation VariantVertex;
		};

	public:
		/** Lifts the metadata function onto the facade so METASOUND_REGISTER_NODE
		 *  works without a wrapping class. Authors who want a wrapping class
		 *  can shadow this with their own static. */
		static FNodeClassMetadata CreateNodeClassMetadata()
		{
			return MetadataFn();
		}

		TVariantNodeFacade(const FNodeData& InNodeData, const TSharedRef<const FNodeClassMetadata>& InClassMetadata)
		: FBasicNode(InNodeData, InClassMetadata)
		, Factory(MakeShared<FFactory, ESPMode::ThreadSafe>(InClassMetadata->DefaultInterface))
		{
#if DO_CHECK
			VariantNodeFacadePrivate::EnsureVariantTypesMatchClassInterface(*InClassMetadata, VariantTypes{});
#endif
		}

		virtual ~TVariantNodeFacade() = default;

		virtual FOperatorFactorySharedRef GetDefaultOperatorFactory() const override
		{
			return Factory;
		}

	private:
		TSharedRef<IOperatorFactory, ESPMode::ThreadSafe> Factory;
	};
} // namespace Metasound

#undef UE_API
