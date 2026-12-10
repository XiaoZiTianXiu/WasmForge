// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "GraphDsl/GraphDslService.h"
#include "GraphDsl/DslTextEdits.h"
#include "Templates/ValueOrError.h"
#include "UObject/Package.h"

// Domain-agnostic fixtures and service-level round-trip helpers for plugin tests.
namespace UE::GraphDsl::TestKit
{
	// Rooted transient asset addressable through the service without a file on disk.
	template <typename TAsset>
	struct TGraphDslAssetFixture
	{
		UPackage* Package = nullptr;
		TAsset* Asset = nullptr;
		FString Path;

		/** Creates the asset from its package and name. Supply a factory when editor initialization is
		 *  required, as it is for Niagara systems. */
		explicit TGraphDslAssetFixture(const TCHAR* PackageName, const TCHAR* AssetName,
			TFunctionRef<TAsset*(UPackage*, const TCHAR*)> Construct)
		{
			Package = CreatePackage(PackageName);
			Package->SetFlags(RF_Transient);
			Package->AddToRoot();
			Asset = Construct(Package, AssetName);
			Asset->AddToRoot();
			Path = Asset->GetPathName();
		}

		explicit TGraphDslAssetFixture(const TCHAR* PackageName, const TCHAR* AssetName = TEXT("Graph"))
			: TGraphDslAssetFixture(PackageName, AssetName, [](UPackage* Pkg, const TCHAR* Name)
				{ return NewObject<TAsset>(Pkg, Name, RF_Public | RF_Standalone | RF_Transactional); })
		{
		}

		~TGraphDslAssetFixture()
		{
			if (Asset) { Asset->RemoveFromRoot(); }
			if (Package) { Package->RemoveFromRoot(); }
		}

		TGraphDslAssetFixture(const TGraphDslAssetFixture&) = delete;
		TGraphDslAssetFixture& operator=(const TGraphDslAssetFixture&) = delete;
	};

	// True when an item line begins with [code]; quoted message text does not match.
	inline bool HasErrorCode(const FString& FormattedError, FName ErrorCode)
	{
		return FormattedError.Contains(
			FString::Printf(TEXT("\n  [%s] "), *ErrorCode.ToString()), ESearchCase::CaseSensitive);
	}

	namespace Private
	{
		struct FRoundTrip
		{
			bool bOk = false;
			FString Error;
			FString WriteDsl;
			FString WriteRevision;
			FString ReadDsl;
			FString ReadRevision;
			TArray<FString> WriteWarnings;
		};

		// Writes and reads through the given domain, returning the first formatted error.
		inline FRoundTrip WriteThenRead(IGraphDslDomain& Domain, const FString& AssetPath, const FString& Dsl, const FString& Scope)
		{
			FRoundTrip Trip;

			TValueOrError<FGraphDslResult, FGraphDslError> WriteResult =
				FGraphDslService::Get().Write(Domain, AssetPath, Dsl, Scope);
			if (WriteResult.HasError())
			{
				Trip.Error = WriteResult.GetError().FormatForModel();
				return Trip;
			}
			Trip.WriteDsl = WriteResult.GetValue().Dsl;
			Trip.WriteRevision = WriteResult.GetValue().Revision;
			Trip.WriteWarnings = WriteResult.GetValue().Warnings;

			TValueOrError<FGraphDslResult, FGraphDslError> ReadResult =
				FGraphDslService::Get().Read(Domain, AssetPath, Scope, /*bIncludePositions=*/false);
			if (ReadResult.HasError())
			{
				Trip.Error = ReadResult.GetError().FormatForModel();
				return Trip;
			}
			Trip.ReadDsl = ReadResult.GetValue().Dsl;
			Trip.ReadRevision = ReadResult.GetValue().Revision;
			Trip.bOk = true;
			return Trip;
		}

		/** Requires the write to produce Expected and the read to reproduce it, returning the
		 *  captured result. */
		inline FRoundTrip ExpectStableRoundTrip(FAutomationTestBase& Test, IGraphDslDomain& Domain, const FString& AssetPath, const FString& Dsl, const FString& Expected, const FString& Scope)
		{
			FRoundTrip Trip = WriteThenRead(Domain, AssetPath, Dsl, Scope);
			if (!Trip.bOk)
			{
				Test.AddError(FString::Printf(TEXT("round trip failed: %s"), *Trip.Error));
				return Trip;
			}
			Test.TestEqual(TEXT("write text == expected canonical text"), Trip.WriteDsl, Expected);
			Test.TestEqual(TEXT("write text == read text (canonical stability)"), Trip.WriteDsl, Trip.ReadDsl);
			Test.TestFalse(TEXT("revision is non-empty"), Trip.WriteRevision.IsEmpty());
			return Trip;
		}

		// Requires the write to fail, with the error code and the message piece when given.
		inline void ExpectRefused(FAutomationTestBase& Test, IGraphDslDomain& Domain, const FString& AssetPath, const FString& Dsl,
			FName Code, const FString& Piece, const FString& Scope)
		{
			TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain, AssetPath, Dsl, Scope);
			if (!Write.HasError())
			{
				Test.AddError(FString::Printf(TEXT("write unexpectedly succeeded:\n%s"), *Write.GetValue().Dsl));
				return;
			}
			const FString Rendered = Write.GetError().FormatForModel();
			if (!Code.IsNone())
			{
				Test.TestTrue(FString::Printf(TEXT("error carries [%s] (got: %s)"), *Code.ToString(), *Rendered), HasErrorCode(Rendered, Code));
			}
			if (!Piece.IsEmpty())
			{
				Test.TestTrue(FString::Printf(TEXT("error mentions '%s' (got: %s)"), *Piece, *Rendered), Rendered.Contains(Piece, ESearchCase::CaseSensitive));
			}
		}

		// A second write of canonical text must reproduce it exactly.
		inline void ExpectIdempotent(FAutomationTestBase& Test, IGraphDslDomain& Domain, const FString& AssetPath, const FString& CanonicalDsl, const FString& Scope)
		{
			TValueOrError<FGraphDslResult, FGraphDslError> Second =
				FGraphDslService::Get().Write(Domain, AssetPath, CanonicalDsl, Scope);
			if (Second.HasError())
			{
				Test.AddError(FString::Printf(TEXT("re-write of canonical text failed: %s"), *Second.GetError().FormatForModel()));
				return;
			}
			Test.TestEqual(TEXT("re-write is idempotent"), Second.GetValue().Dsl, CanonicalDsl);
		}

		struct FEditEquivalence
		{
			bool bOk = false;
			FString Dsl;
			TArray<FString> Warnings;
		};

		/**
		 * Compares Edit with a complete Write on a separate asset. Replacement keys match a canonical
		 * read of BaseText and therefore must use canonical spelling.
		 */
		inline FEditEquivalence RunEditEquivalence(
			FAutomationTestBase& Test, IGraphDslDomain& Domain, const FString& PathA, const FString& PathB,
			const FString& BaseText, const TArray<TPair<FString, FString>>& Replacements, bool bExpectFastPath,
			const FString& Scope)
		{
			TValueOrError<FGraphDslResult, FGraphDslError> Write = FGraphDslService::Get().Write(Domain, PathA, BaseText, Scope);
			if (Write.HasError())
			{
				Test.AddError(FString::Printf(TEXT("base write failed: %s"), *Write.GetError().FormatForModel()));
				return {};
			}
			TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(Domain, PathA, Scope, /*bIncludePositions=*/false);
			if (Read.HasError())
			{
				Test.AddError(FString::Printf(TEXT("baseline read failed: %s"), *Read.GetError().FormatForModel()));
				return {};
			}
			const FString Baseline = Read.GetValue().Dsl;

			TArray<FDslTextEdit> Edits;
			FString TwinText = Baseline;
			for (const TPair<FString, FString>& Replacement : Replacements)
			{
				if (!Test.TestTrue(FString::Printf(TEXT("baseline contains '%s'"), *Replacement.Key), Baseline.Contains(Replacement.Key, ESearchCase::CaseSensitive)))
				{
					Test.AddInfo(FString::Printf(TEXT("baseline was:\n%s"), *Baseline));
					return {};
				}
				Edits.Add(FDslTextEdit{ Replacement.Key, Replacement.Value, false });
				TwinText = TwinText.Replace(*Replacement.Key, *Replacement.Value, ESearchCase::CaseSensitive);
			}

			TValueOrError<FGraphDslResult, FGraphDslError> Edited = FGraphDslService::Get().Edit(Domain, PathA, Edits, Read.GetValue().Revision, Scope);
			if (Edited.HasError())
			{
				Test.AddError(FString::Printf(TEXT("edit failed: %s"), *Edited.GetError().FormatForModel()));
				return {};
			}
			Test.TestEqual(TEXT("edit path (fast vs escalated)"), Edited.GetValue().bUsedFastPath, bExpectFastPath);

			TValueOrError<FGraphDslResult, FGraphDslError> Twin = FGraphDslService::Get().Write(Domain, PathB, TwinText, Scope);
			if (Twin.HasError())
			{
				Test.AddError(FString::Printf(TEXT("twin coarse write failed: %s"), *Twin.GetError().FormatForModel()));
				return {};
			}
			Test.TestEqual(TEXT("fast-path result == coarse rebuild of the same text"), Edited.GetValue().Dsl, Twin.GetValue().Dsl);
			return FEditEquivalence{ true, Edited.GetValue().Dsl, Edited.GetValue().Warnings };
		}
	}

	/** State passed to ExtraCheck. The live asset supports checks that text cannot express, such as
	 *  object identity or positions. */
	template <typename TAsset>
	struct TCaseResult
	{
		TAsset* Asset = nullptr;
		FString Dsl;
		TArray<FString> Warnings;
	};

	/**
	 * Registers a dialect's round-trip, refusal, and edit-equivalence cases with FGraphDslService.
	 * Call Register() inside Describe(); the domain must outlive the registered callbacks.
	 */
	template <typename TAsset>
	struct TDialectConformance
	{
		/** A document that must read back byte-identically (or as Expected, when the write
		 *  canonicalizes it) and, by default, remain unchanged by a second write. */
		struct FRoundTripCase
		{
			FString Name;
			FString Doc;
			bool bCheckIdempotent = true;
			// Initializes live state that Doc cannot express. Runs before Doc is written.
			TFunction<void(TAsset&)> Setup;
			// Checks live state after round-trip success and before the optional second write.
			TFunction<void(FAutomationTestBase&, const TCaseResult<TAsset>&)> ExtraCheck;
			// Scope passed to Write and Read; empty for the whole document.
			FString Scope;
			// The canonical text the write produces; empty when Doc is already canonical.
			FString Expected;
		};

		// A document the write must refuse with Code, mentioning Piece when given.
		struct FRefusedCase
		{
			FString Name;
			FString Doc;
			FName Code;
			FString Piece;
			TFunction<void(TAsset&)> Setup;
			FString Scope;
		};

		/**
		 * Replacements whose Edit result must match a complete Write on a separate asset. Keys match a
		 * canonical read of BaseDoc and must use canonical spelling.
		 */
		struct FEditCase
		{
			FString Name;
			FString BaseDoc;
			TArray<TPair<FString, FString>> Replacements;
			bool bExpectFastPath = true;
			/** Initializes the edited asset before BaseDoc is written. Scoped cases also initialize
			 * the comparison asset so the scope resolves on both. */
			TFunction<void(TAsset&)> Setup;
			// Checks the edited asset after a successful equivalence comparison.
			TFunction<void(FAutomationTestBase&, const TCaseResult<TAsset>&)> ExtraCheck;
			// Scope passed through both the edit and comparison paths; empty for the whole document.
			FString Scope;
		};

		TArray<FRoundTripCase> RoundTripCases;
		TArray<FRefusedCase> RefusedCases;
		TArray<FEditCase> EditCases;

		// Domain used for every case. It must outlive the registered test callbacks.
		IGraphDslDomain* Domain = nullptr;

		/** When true, asserts that every successful Write and Edit advances GetChangeCounter. Enable
		 * only for domains that return a non-zero counter; zero selects raise-and-hash staleness checks. */
		bool bExpectChangeCounter = false;

		// Creates fixtures; supply a factory when NewObject alone is insufficient.
		TFunction<TAsset*(UPackage*, const TCHAR*)> FixtureFactory;

		// Fixture name; set it when the dialect includes the asset name in its document.
		FString AssetName = TEXT("Graph");

		void Register(FAutomationSpecBase& Spec) const
		{
			checkf(Domain != nullptr, TEXT("TDialectConformance<%s>::Domain must be set before Register()."),
				*TAsset::StaticClass()->GetName());
			IGraphDslDomain* const DomainPtr = Domain;

			const FString AssetTag = TAsset::StaticClass()->GetName();
			const TFunction<TAsset*(UPackage*, const TCHAR*)> Factory = FixtureFactory
				? FixtureFactory
				: TFunction<TAsset*(UPackage*, const TCHAR*)>([](UPackage* Pkg, const TCHAR* Name)
					{ return NewObject<TAsset>(Pkg, Name, RF_Public | RF_Standalone | RF_Transactional); });

			for (const FRoundTripCase& Case : RoundTripCases)
			{
				/** Hash package paths from case names so separately declared groups do not create
				 *  fixtures at the same path. */
				const FString PackagePath = FString::Printf(TEXT("/Temp/GraphDslConformanceRT_%s_%u"), *AssetTag, GetTypeHash(Case.Name));
				Spec.It(FString::Printf(TEXT("round-trips %s"), *Case.Name), [&Spec, Case, PackagePath, Factory, LocalAssetName = AssetName, DomainPtr, bExpectCounter = bExpectChangeCounter]()
				{
					TGraphDslAssetFixture<TAsset> Fixture(*PackagePath, *LocalAssetName, Factory);
					if (Case.Setup)
					{
						Case.Setup(*Fixture.Asset);
					}
					const uint64 CounterBefore = DomainPtr->GetChangeCounter(Fixture.Asset);
					const Private::FRoundTrip Trip = Private::ExpectStableRoundTrip(Spec, *DomainPtr, Fixture.Path, Case.Doc,
						Case.Expected.IsEmpty() ? Case.Doc : Case.Expected, Case.Scope);
					if (bExpectCounter && Trip.bOk)
					{
						Spec.TestTrue(TEXT("the write moved the domain's change counter"),
							DomainPtr->GetChangeCounter(Fixture.Asset) != CounterBefore);
					}
					if (Case.ExtraCheck && Trip.bOk)
					{
						Case.ExtraCheck(Spec, TCaseResult<TAsset>{ Fixture.Asset, Trip.WriteDsl, Trip.WriteWarnings });
					}
					if (Case.bCheckIdempotent && Trip.bOk)
					{
						Private::ExpectIdempotent(Spec, *DomainPtr, Fixture.Path, Trip.WriteDsl, Case.Scope);
					}
				});
			}

			for (const FRefusedCase& Case : RefusedCases)
			{
				const FString PackagePath = FString::Printf(TEXT("/Temp/GraphDslConformanceRefused_%s_%u"), *AssetTag, GetTypeHash(Case.Name));
				Spec.It(FString::Printf(TEXT("refuses %s"), *Case.Name), [&Spec, Case, PackagePath, Factory, LocalAssetName = AssetName, DomainPtr]()
				{
					TGraphDslAssetFixture<TAsset> Fixture(*PackagePath, *LocalAssetName, Factory);
					if (Case.Setup)
					{
						Case.Setup(*Fixture.Asset);
					}
					Private::ExpectRefused(Spec, *DomainPtr, Fixture.Path, Case.Doc, Case.Code, Case.Piece, Case.Scope);
				});
			}

			for (const FEditCase& Case : EditCases)
			{
				// Use the same case-name key as round-trip fixtures.
				const uint32 Key = GetTypeHash(Case.Name);
				const FString PathA = FString::Printf(TEXT("/Temp/GraphDslConformanceEditA_%s_%u"), *AssetTag, Key);
				const FString PathB = FString::Printf(TEXT("/Temp/GraphDslConformanceEditB_%s_%u"), *AssetTag, Key);
				Spec.It(FString::Printf(TEXT("edits %s"), *Case.Name), [&Spec, Case, PathA, PathB, Factory, LocalAssetName = AssetName, DomainPtr, bExpectCounter = bExpectChangeCounter]()
				{
					TGraphDslAssetFixture<TAsset> FixtureA(*PathA, *LocalAssetName, Factory);
					TGraphDslAssetFixture<TAsset> FixtureB(*PathB, *LocalAssetName, Factory);
					if (Case.Setup)
					{
						Case.Setup(*FixtureA.Asset);
						if (!Case.Scope.IsEmpty())
						{
							Case.Setup(*FixtureB.Asset);
						}
					}
					const uint64 CounterBefore = DomainPtr->GetChangeCounter(FixtureA.Asset);
					const Private::FEditEquivalence Edited = Private::RunEditEquivalence(
						Spec, *DomainPtr, FixtureA.Path, FixtureB.Path, Case.BaseDoc, Case.Replacements, Case.bExpectFastPath, Case.Scope);
					if (bExpectCounter && Edited.bOk)
					{
						Spec.TestTrue(TEXT("the edit moved the domain's change counter"),
							DomainPtr->GetChangeCounter(FixtureA.Asset) != CounterBefore);
					}
					if (Case.ExtraCheck && Edited.bOk)
					{
						Case.ExtraCheck(Spec, TCaseResult<TAsset>{ FixtureA.Asset, Edited.Dsl, Edited.Warnings });
					}
				});
			}
		}
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
