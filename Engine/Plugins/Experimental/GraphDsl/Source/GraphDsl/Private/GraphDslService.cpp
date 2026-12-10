// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/GraphDslService.h"

#include "GraphDsl/DslFormArgs.h"
#include "GraphDsl/DslFormatter.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/DslParser.h"
#include "GraphDsl/GraphDslAssetGuard.h"
#include "GraphDsl/GraphDslDiffPlanner.h"
#include "GraphDsl/GraphDslErrorCodes.h"
#include "GraphDsl/GraphDslLowerKit.h"
#include "GraphDslAutoLayout.h"
#include "GraphDslTransaction.h"
#include "Internationalization/Text.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "UObject/Object.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "GraphDslService"

namespace UE::GraphDsl
{
	namespace
	{
		// Loads the object at AssetPath, refusing without loading a path CheckAssetLoadOpensNoPackage refuses.
		UObject* LoadAsset(const FString& AssetPath, FGraphDslError& OutError)
		{
			if (TOptional<FGraphDslError> Refusal = CheckAssetLoadOpensNoPackage(AssetPath))
			{
				OutError = MoveTemp(*Refusal);
				return nullptr;
			}
			UObject* Asset = LoadObject<UObject>(nullptr, *AssetPath);
			if (Asset == nullptr)
			{
				OutError = FGraphDslError::Make(ErrorCodes::AssetLoadFailed, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("Could not load an asset at '%s'."), *AssetPath));
			}
			return Asset;
		}

		// Records that the failure's rollback was not confirmed, keeping the original reason first.
		void AppendUnverifiedRollback(FGraphDslError& Error)
		{
			Error.Items.Add(FGraphDslErrorItem{ ErrorCodes::RollbackUnverified,
				TEXT("the rollback for this failure could not be verified; changes may remain in the asset.") });
		}

		bool AnyFormHasPositions(const TArray<FDslForm>& Forms)
		{
			for (const FDslForm& Form : Forms)
			{
				if (Form.FindKeywordValue(Meta::PosToken) != nullptr)
				{
					return true;
				}
				if (AnyFormHasPositions(Form.Items))
				{
					return true;
				}
			}
			return false;
		}

		// The core validates spelling only; domains interpret segment names and depth.
		bool ValidateScopeSpelling(const FString& Scope, FGraphDslError& OutError)
		{
			// Backtick escapes leave control characters visible for validation here.
			for (const TCHAR Char : Scope)
			{
				if (Char < TEXT(' '))
				{
					OutError = FGraphDslError::Make(ErrorCodes::MalformedScope, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("scope \"%s\" has a segment containing a control character."), *Scope));
					return false;
				}
			}
			for (const FString& Segment : Names::SplitScopeSegments(Scope))
			{
				if (Segment.IsEmpty())
				{
					OutError = FGraphDslError::Make(ErrorCodes::MalformedScope, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("scope \"%s\" has an empty segment - a scope is '/'-separated non-empty segment names (empty scope = the whole asset)."),
						*Scope));
					return false;
				}
			}
			return true;
		}

		FGraphDslError MakeParseError(const FDslParseError& ParseError)
		{
			FGraphDslError Error;
			Error.Kind = EGraphDslErrorKind::Parse;
			Error.Items.Add(FGraphDslErrorItem{ ErrorCodes::ParseFailed, ParseError.Message, ParseError.Token, ParseError.Line });
			return Error;
		}

		// Warn when unattached comments would disappear from canonical text.
		void AppendDanglingCommentWarnings(const TArray<FDslDanglingComment>& Dangling, TArray<FString>& OutWarnings)
		{
			for (const FDslDanglingComment& Dropped : Dangling)
			{
				OutWarnings.Add(DanglingCommentWarning(Dropped));
			}
		}

		// Shared raise-strip-format-hash pipeline for reads, staleness checks, and verification.
		struct FRaisedDocument
		{
			TArray<FDslForm> AnnotatedForms;
			FString Dsl;
			FString Revision;
			bool bPositionsInText = false;
		};

		bool RaiseCanonical(
			IGraphDslDomain& Domain, UObject* Asset, const FString& Scope,
			bool bKeepPositionsInText, FRaisedDocument& Out, FGraphDslError& OutError)
		{
			// Keep positions in the planner baseline, but hash exactly the text shown to the caller.
			Out.AnnotatedForms.Reset();
			if (!Domain.Raise(Asset, Scope, Out.AnnotatedForms, OutError))
			{
				return false;
			}
			TSet<FDslName> BlockHeads;
			for (const FString& Head : Domain.GetInfo().DisplayBlockHeads)
			{
				BlockHeads.Add(FDslName(Head));
			}
			const TSet<FDslName>* BlockHeadsArg = BlockHeads.IsEmpty() ? nullptr : &BlockHeads;
			Out.bPositionsInText = bKeepPositionsInText && AnyFormHasPositions(Out.AnnotatedForms);
			if (Out.bPositionsInText)
			{
				Out.Dsl = FDslFormatter::Format(Out.AnnotatedForms, BlockHeadsArg);
			}
			else
			{
				TArray<FDslForm> DisplayForms = Out.AnnotatedForms;
				RemoveMetaKeywordPairs(DisplayForms, Meta::PosToken);
				Out.Dsl = FDslFormatter::Format(DisplayForms, BlockHeadsArg);
			}
			Out.Revision = FGraphDslSessionManager::ComputeRevisionToken(Out.Dsl);
			return true;
		}

		void RecordSession(
			FGraphDslSessionManager& Sessions, const FString& AssetPath, const FString& Scope,
			IGraphDslDomain& Domain, UObject* Asset, FRaisedDocument&& Doc)
		{
			FGraphDslSession Session;
			Session.AssetPath = AssetPath;
			Session.Scope = Scope;
			Session.DomainName = Domain.GetInfo().DomainName;
			Session.AnnotatedForms = MoveTemp(Doc.AnnotatedForms);
			Session.bPositionsInText = Doc.bPositionsInText;
			Session.BaselineText = MoveTemp(Doc.Dsl);
			Session.RevisionToken = MoveTemp(Doc.Revision);
			Session.DomainChangeCounter = Domain.GetChangeCounter(Asset);
			Sessions.Record(MoveTemp(Session));
		}

		// Without a change counter, compares a fresh raise against the exact displayed baseline.
		bool HasAssetChangedSince(IGraphDslDomain& Domain, UObject* Asset, const FString& Scope, const FGraphDslSession& Session,
			bool& bOutChanged, FGraphDslError& OutError)
		{
			const uint64 CurrentCounter = Domain.GetChangeCounter(Asset);
			if (CurrentCounter != 0 || Session.DomainChangeCounter != 0)
			{
				bOutChanged = CurrentCounter != Session.DomainChangeCounter;
				return true;
			}
			FRaisedDocument Current;
			if (!RaiseCanonical(Domain, Asset, Scope, Session.bPositionsInText, Current, OutError))
			{
				return false;
			}
			bOutChanged = Current.Revision != Session.RevisionToken;
			return true;
		}

		// Full rebuilds and incremental fallback must validate and lay out identical form trees.
		bool PrepareFormsForLower(const FGraphDslDomainInfo& Info, TArray<FDslForm>& Forms, FGraphDslError& OutError)
		{
			// Textual :!id is tolerated but never reaches a domain; identity lives in InternalNodeId.
			RemoveMetaKeywordPairs(Forms, Meta::IdToken);
			if (Info.ContainerHeads.Num() > 0)
			{
				for (const FDslForm& Form : Forms)
				{
					const FString Head = Form.Head();
					if (!Info.ContainerHeads.Contains(Head))
					{
						TArray<FString> Allowed;
						Allowed.Append(Info.ContainerHeads);
						OutError = FGraphDslError::Make(ErrorCodes::UnknownTopLevelForm, EGraphDslErrorKind::UnknownHead,
							FString::Printf(TEXT("Top-level form '%s' is not a container or entry. Allowed: %s."),
								Head.IsEmpty() ? TEXT("(non-list)") : *Head, *FString::Join(Allowed, TEXT(", "))),
							Head, Form.Line);
						return false;
					}
				}
			}
			if (!Info.bDomainOwnsLayout)
			{
				InjectAutoLayout(Forms);
			}
			return true;
		}

		// Deletes tombstoned entries; a missing entry is an idempotent success with a warning.
		bool DeleteTombstonedEntries(
			IGraphDslDomain& Domain, UObject* Asset, const FString& Scope, const TArray<FGraphDslTombstone>& Tombstones,
			TArray<FString>& OutWarnings, FGraphDslError& OutError)
		{
			for (const FGraphDslTombstone& Tombstone : Tombstones)
			{
				FGraphDslError DeleteError;
				switch (Domain.DeleteEntry(Asset, Scope, Tombstone.Head, Tombstone.Name, DeleteError))
				{
				case EGraphDslDeleteEntry::Deleted:
					break;
				case EGraphDslDeleteEntry::NotFound:
					OutWarnings.Add(FString::Printf(
						TEXT("no (%s) named '%s' to delete; nothing changed"),
						*Tombstone.Head, *Tombstone.Name));
					break;
				case EGraphDslDeleteEntry::Failed:
				case EGraphDslDeleteEntry::NotSupported:
					OutError = MoveTemp(DeleteError);
					return false;
				}
			}
			return true;
		}

		// Tombstone identity is the declared head and the case-folded entry name.
		bool IsTombstoned(const FDslForm& Form, const TArray<FGraphDslTombstone>& Tombstones)
		{
			if (Form.Kind != EDslFormKind::List || Form.Items.Num() < 2 || Form.Items[1].Kind != EDslFormKind::Symbol)
			{
				return false;
			}
			const FString Head = Form.Head();
			return Tombstones.ContainsByPredicate([&Head, &Form](const FGraphDslTombstone& Tombstone)
			{
				return Tombstone.Head.Equals(Head, ESearchCase::IgnoreCase)
					&& Tombstone.Name.Equals(Form.Items[1].StringValue, ESearchCase::IgnoreCase);
			});
		}

		const TCHAR* DeltaKindName(EGraphDslDeltaKind Kind)
		{
			switch (Kind)
			{
			case EGraphDslDeltaKind::CreateNode:    return TEXT("CreateNode");
			case EGraphDslDeltaKind::DeleteNode:    return TEXT("DeleteNode");
			case EGraphDslDeltaKind::RenameNode:    return TEXT("RenameNode");
			case EGraphDslDeltaKind::Connect:       return TEXT("Connect");
			case EGraphDslDeltaKind::Disconnect:    return TEXT("Disconnect");
			case EGraphDslDeltaKind::SetValue:      return TEXT("SetValue");
			case EGraphDslDeltaKind::ClearValue:    return TEXT("ClearValue");
			case EGraphDslDeltaKind::SetPosition:   return TEXT("SetPosition");
			case EGraphDslDeltaKind::SetNote:       return TEXT("SetNote");
			case EGraphDslDeltaKind::SetNotePinned: return TEXT("SetNotePinned");
			case EGraphDslDeltaKind::SetParamDefault:   return TEXT("SetParamDefault");
			case EGraphDslDeltaKind::ClearParamDefault: return TEXT("ClearParamDefault");
			case EGraphDslDeltaKind::ReLowerEntry:  return TEXT("ReLowerEntry");
			default:                                return TEXT("Delta");
			}
		}

		FString DeltaWhere(const FGraphDslDelta& Delta)
		{
			if (!Delta.BindName.IsEmpty()) { return Delta.BindName; }
			if (!Delta.Entry.IsEmpty()) { return Delta.Entry; }
			return Delta.NodeId;
		}

		// Resolve created names and renamed baseline IDs before dispatching incremental operations.
		EGraphDslOpResult ApplyDelta(
			UObject* Asset, const FString& Scope, IGraphDslDomain& Domain,
			const FGraphDslDelta& Delta, TMap<FDslName, FString>& CreatedIds,
			TMap<FString, FString>& RenamedIds, FGraphDslError& OutError)
		{
			const FGraphDslOpContext Ctx{ Scope, Delta.Entry, Delta.EntryHead };

			/** Created bind names are entry-scoped. Include both the container head and entry name because
			 * different container heads may use the same entry name. */
			auto CreatedKey = [&Delta](const FString& BindName) -> FDslName
			{
				return FDslName(FString::Printf(TEXT("%s\x1f%s\x1f%s"), *Delta.EntryHead, *Delta.Entry, *BindName));
			};

			auto MapId = [&RenamedIds](const FString& NodeId) -> FString
			{
				const FString* Renamed = RenamedIds.Find(NodeId);
				return Renamed != nullptr ? *Renamed : NodeId;
			};
			// The created-name tag prevents an equal-looking baseline ID from being rewritten.
			auto ResolveRef = [&CreatedIds, &CreatedKey, &MapId](const FGraphDslNodeRef& Ref) -> FString
			{
				if (Ref.bIsCreatedName)
				{
					if (const FString* Id = CreatedIds.Find(CreatedKey(Ref.Value)))
					{
						return *Id;
					}
				}
				return MapId(Ref.Value);
			};
			auto Endpoint = [&ResolveRef](const FGraphDslNodeRef& Ref, const FString& Pin) -> FGraphDslEndpoint
			{
				return FGraphDslEndpoint{ ResolveRef(Ref), Pin };
			};

			switch (Delta.Kind)
			{
			case EGraphDslDeltaKind::CreateNode:
			{
				FString OutNodeId;
				const EGraphDslOpResult Result = Domain.CreateNode(Asset, Ctx, Delta.BindName, Delta.Form, OutNodeId, OutError);
				if (Result == EGraphDslOpResult::Succeeded)
				{
					CreatedIds.Add(CreatedKey(Delta.BindName), OutNodeId);
				}
				return Result;
			}
			case EGraphDslDeltaKind::DeleteNode:
				return Domain.DeleteNode(Asset, Ctx, MapId(Delta.NodeId), OutError);
			case EGraphDslDeltaKind::RenameNode:
			{
				FString OutNewId;
				const EGraphDslOpResult Result = Domain.RenameNode(Asset, Ctx, MapId(Delta.NodeId), Delta.BindName, OutNewId, OutError);
				if (Result == EGraphDslOpResult::Succeeded && !OutNewId.IsEmpty())
				{
					// Later deltas still carry the baseline ID.
					RenamedIds.Add(Delta.NodeId, OutNewId);
				}
				return Result;
			}
			case EGraphDslDeltaKind::Connect:
				return Domain.Connect(Asset, Ctx, Endpoint(Delta.Src, Delta.SrcPin), Endpoint(Delta.Dst, Delta.DstPin), OutError);
			case EGraphDslDeltaKind::Disconnect:
				return Domain.Disconnect(Asset, Ctx, Endpoint(Delta.Src, Delta.SrcPin), Endpoint(Delta.Dst, Delta.DstPin), OutError);
			case EGraphDslDeltaKind::SetValue:
				return Domain.SetValue(Asset, Ctx, MapId(Delta.NodeId), Delta.Key, Delta.Form, OutError);
			case EGraphDslDeltaKind::ClearValue:
				return Domain.ClearValue(Asset, Ctx, MapId(Delta.NodeId), Delta.Key, OutError);
			case EGraphDslDeltaKind::SetPosition:
				return Domain.SetPosition(Asset, Ctx, MapId(Delta.NodeId), Delta.Position.X, Delta.Position.Y, OutError);
			case EGraphDslDeltaKind::SetNote:
				return Domain.SetNote(Asset, Ctx, MapId(Delta.NodeId), Delta.Text, OutError);
			case EGraphDslDeltaKind::SetNotePinned:
				return Domain.SetNotePinned(Asset, Ctx, MapId(Delta.NodeId), Delta.bPinned, OutError);
			case EGraphDslDeltaKind::SetParamDefault:
				return Domain.SetParamDefault(Asset, Ctx, Delta.Key, Delta.Form, OutError);
			case EGraphDslDeltaKind::ClearParamDefault:
				return Domain.ClearParamDefault(Asset, Ctx, Delta.Key, OutError);
			default:
				OutError = FGraphDslError::Make(ErrorCodes::UnhandledDelta, EGraphDslErrorKind::Internal,
					FString::Printf(TEXT("unhandled %s on '%s' (line %d)"),
						DeltaKindName(Delta.Kind), *DeltaWhere(Delta), Delta.Line));
				return EGraphDslOpResult::Failed;
			}
		}
	}

	// Defined in GraphDslModule.cpp, which owns the instance.
	FGraphDslService& GetGraphDslServiceInstance();

	FGraphDslService& FGraphDslService::Get()
	{
		return GetGraphDslServiceInstance();
	}

	TValueOrError<FGraphDslResult, FGraphDslError> FGraphDslService::Read(IGraphDslDomain& Domain, const FString& AssetPath, const FString& InScope, bool bIncludePositions)
	{
		FGraphDslError ScopeError;
		if (!ValidateScopeSpelling(InScope, ScopeError))
		{
			return MakeError(MoveTemp(ScopeError));
		}
		// Equivalent quoted and unquoted scope spellings share one session.
		const FString Scope = Names::CanonicalScope(InScope);
		FGraphDslError LoadError;
		UObject* Asset = LoadAsset(AssetPath, LoadError);
		if (Asset == nullptr)
		{
			return MakeError(MoveTemp(LoadError));
		}

		FRaisedDocument Doc;
		FGraphDslError Error;
		if (!RaiseCanonical(Domain, Asset, Scope, bIncludePositions, Doc, Error))
		{
			return MakeError(MoveTemp(Error));
		}

		FGraphDslResult Result;
		Result.Dsl = Doc.Dsl;
		Result.Revision = Doc.Revision;
		// Canonicalize the session path so lookup and invalidation cannot disagree on asset spelling.
		RecordSession(Sessions, Asset->GetPathName(), Scope, Domain, Asset, MoveTemp(Doc));

		return MakeValue(MoveTemp(Result));
	}

	TValueOrError<FGraphDslResult, FGraphDslError> FGraphDslService::Write(IGraphDslDomain& Domain, const FString& AssetPath, const FString& Dsl, const FString& InScope)
	{
		FGraphDslError ScopeError;
		if (!ValidateScopeSpelling(InScope, ScopeError))
		{
			return MakeError(MoveTemp(ScopeError));
		}
		// Equivalent quoted and unquoted scope spellings share one session.
		const FString Scope = Names::CanonicalScope(InScope);
		FGraphDslError LoadError;
		UObject* Asset = LoadAsset(AssetPath, LoadError);
		if (Asset == nullptr)
		{
			return MakeError(MoveTemp(LoadError));
		}

		TArray<FDslDanglingComment> DanglingComments;
		TValueOrError<TArray<FDslForm>, FDslParseError> Parsed = FDslParser::Parse(Dsl, &DanglingComments);
		if (Parsed.HasError())
		{
			return MakeError(MakeParseError(Parsed.GetError()));
		}
		TArray<FDslForm> Forms = Parsed.StealValue();

		TArray<FGraphDslTombstone> Tombstones;
		FGraphDslError TombstoneError;
		if (!ExtractTombstones(Forms, Domain.GetInfo(), Tombstones, TombstoneError))
		{
			return MakeError(MoveTemp(TombstoneError));
		}

		// Diff against the caller's current session so entries whose text is unchanged keep their nodes and layout.
		const FString SessionPath = Asset->GetPathName();
		const bool bPlanTombstones = Domain.GetInfo().bStatementMatching;
		const FGraphDslSession* Session = (Tombstones.IsEmpty() || bPlanTombstones)
			? Sessions.Find(SessionPath, Scope, Domain.GetInfo().DomainName) : nullptr;
		bool bAssetChanged = true;
		FGraphDslError DiscardedError;
		bool bSessionCurrent = Session != nullptr
			&& HasAssetChangedSince(Domain, Asset, Scope, *Session, bAssetChanged, DiscardedError) && !bAssetChanged;

		/** A scope the caller has not read, inside a document it has: unchanged since that read, the scope's baseline
		 * is what reading it now returns, so its entries keep their nodes as they would after reading the scope. */
		FGraphDslSession DerivedSession;
		if (!bSessionCurrent && Session == nullptr && Domain.GetInfo().bStatementMatching && !Scope.IsEmpty())
		{
			const FGraphDslSession* DocumentSession = Sessions.Find(SessionPath, FString(), Domain.GetInfo().DomainName);
			bool bDocumentChanged = true;
			FRaisedDocument Raised;
			if (DocumentSession != nullptr
				&& HasAssetChangedSince(Domain, Asset, FString(), *DocumentSession, bDocumentChanged, DiscardedError) && !bDocumentChanged
				&& RaiseCanonical(Domain, Asset, Scope, DocumentSession->bPositionsInText, Raised, DiscardedError))
			{
				DerivedSession.AnnotatedForms = MoveTemp(Raised.AnnotatedForms);
				DerivedSession.bPositionsInText = Raised.bPositionsInText;
				Session = &DerivedSession;
				bSessionCurrent = true;
			}
		}
		TValueOrError<FGraphDslResult, FGraphDslError> Result = bSessionCurrent
			? ApplyAgainstSession(Asset, SessionPath, Scope, Domain, *Session, MoveTemp(Forms), /*bWarnOnRebuild*/ false, MoveTemp(Tombstones))
			: BuildFromForms(Asset, SessionPath, Scope, Domain, MoveTemp(Forms), MoveTemp(Tombstones));
		if (Result.HasValue())
		{
			AppendDanglingCommentWarnings(DanglingComments, Result.GetValue().Warnings);
			Result.GetValue().bDslMatchesInput = Result.GetValue().Dsl.Equals(Dsl, ESearchCase::CaseSensitive);
		}
		return Result;
	}

	TValueOrError<FGraphDslResult, FGraphDslError> FGraphDslService::Edit(IGraphDslDomain& Domain, const FString& AssetPath, const TArray<FDslTextEdit>& Edits, const FString& Revision, const FString& InScope)
	{
		FGraphDslError ScopeError;
		if (!ValidateScopeSpelling(InScope, ScopeError))
		{
			return MakeError(MoveTemp(ScopeError));
		}
		// Equivalent quoted and unquoted scope spellings share one session.
		const FString Scope = Names::CanonicalScope(InScope);
		FGraphDslError LoadError;
		UObject* Asset = LoadAsset(AssetPath, LoadError);
		if (Asset == nullptr)
		{
			return MakeError(MoveTemp(LoadError));
		}
		const FString SessionPath = Asset->GetPathName();

		const FGraphDslSession* Session = Sessions.Find(SessionPath, Scope, Domain.GetInfo().DomainName);
		if (Session == nullptr)
		{
			return MakeError(FGraphDslError::Make(ErrorCodes::NoReadSession, EGraphDslErrorKind::StaleRevision,
				TEXT("Read this asset before editing so edits anchor to its current contents.")));
		}

		bool bAssetChanged = false;
		FGraphDslError RaiseError;
		if (!HasAssetChangedSince(Domain, Asset, Scope, *Session, bAssetChanged, RaiseError))
		{
			return MakeError(MoveTemp(RaiseError));
		}
		if (bAssetChanged)
		{
			return MakeError(FGraphDslError::Make(ErrorCodes::StaleRevision, EGraphDslErrorKind::StaleRevision,
				TEXT("This asset changed since you last read it. Read it again to get the current DSL, then re-anchor your edits to it.")));
		}

		if (Revision != Session->RevisionToken)
		{
			return MakeError(FGraphDslError::Make(ErrorCodes::RevisionMismatch, EGraphDslErrorKind::StaleRevision,
				TEXT("The revision token does not match your last read of this asset. Read it again, then re-anchor your edits.")));
		}

		TValueOrError<FString, FDslTextEditError> Patched = ApplyTextEdits(Session->BaselineText, Edits);
		if (Patched.HasError())
		{
			return MakeError(FGraphDslError::Make(Patched.GetError().ErrorCode, EGraphDslErrorKind::ApplyFailed, Patched.GetError().Message));
		}
		TArray<FDslDanglingComment> DanglingComments;
		TValueOrError<TArray<FDslForm>, FDslParseError> Parsed = FDslParser::Parse(Patched.GetValue(), &DanglingComments);
		if (Parsed.HasError())
		{
			return MakeError(MakeParseError(Parsed.GetError()));
		}
		TArray<FDslForm> NewForms = Parsed.StealValue();

		/** Tombstones take the rebuild path so deletion and upsert happen in one mutation, unless the
		 * domain matches statements: then the plan deletes only the tombstoned entries. */
		TArray<FGraphDslTombstone> Tombstones;
		FGraphDslError TombstoneError;
		if (!ExtractTombstones(NewForms, Domain.GetInfo(), Tombstones, TombstoneError))
		{
			return MakeError(MoveTemp(TombstoneError));
		}
		if (!Tombstones.IsEmpty() && !Domain.GetInfo().bStatementMatching)
		{
			TValueOrError<FGraphDslResult, FGraphDslError> Result = BuildFromForms(
				Asset, SessionPath, Scope, Domain, MoveTemp(NewForms), MoveTemp(Tombstones));
			if (Result.HasValue())
			{
				Result.GetValue().Warnings.Insert(
					TEXT("edit took the full-rebuild path: the document deletes entries"), 0);
				AppendDanglingCommentWarnings(DanglingComments, Result.GetValue().Warnings);
				Result.GetValue().bDslMatchesInput = Result.GetValue().Dsl.Equals(Patched.GetValue(), ESearchCase::CaseSensitive);
			}
			return Result;
		}

		TValueOrError<FGraphDslResult, FGraphDslError> Result = ApplyAgainstSession(
			Asset, SessionPath, Scope, Domain, *Session, MoveTemp(NewForms), /*bWarnOnRebuild*/ true, MoveTemp(Tombstones));
		if (Result.HasValue())
		{
			AppendDanglingCommentWarnings(DanglingComments, Result.GetValue().Warnings);
			Result.GetValue().bDslMatchesInput = Result.GetValue().Dsl.Equals(Patched.GetValue(), ESearchCase::CaseSensitive);
		}
		return Result;
	}

	TValueOrError<FGraphDslResult, FGraphDslError> FGraphDslService::ApplyAgainstSession(
		UObject* Asset, const FString& AssetPath, const FString& Scope, IGraphDslDomain& Domain,
		const FGraphDslSession& Session, TArray<FDslForm> NewForms, bool bWarnOnRebuild,
		TArray<FGraphDslTombstone> Tombstones)
	{
		// Cache schema lookups per node type while planning this edit.
		TMap<FString, TArray<FString>> SchemaCache;
		auto IsDeterminingKey = [&Domain, &SchemaCache, Asset](const FString& NodeType, const FString& Key) -> bool
		{
			const TArray<FString>* Keys = SchemaCache.Find(NodeType);
			if (Keys == nullptr)
			{
				// Treat unavailable schemas as having no shape-changing keys; Lower reports invalid types.
				FGraphDslNodeSchema Schema;
				FGraphDslError DiscardedError;
				Domain.GetNodeSchema(Asset, NodeType, Schema, DiscardedError);
				Keys = &SchemaCache.Add(NodeType, MoveTemp(Schema.DeterminingKeys));
			}
			// Keys arrive parser-decoded; do not run Names::DecodeSegment on them again.
			for (const FString& DeterminingKey : *Keys)
			{
				// Members of a determining struct property are also determining.
				if (DeterminingKey == Key || Key.StartsWith(DeterminingKey + TEXT(".")))
				{
					return true;
				}
			}
			return false;
		};

		TArray<FDslForm> SurvivingBaseline;
		if (!Tombstones.IsEmpty())
		{
			SurvivingBaseline = Session.AnnotatedForms;
			SurvivingBaseline.RemoveAll([&Tombstones](const FDslForm& Form) { return IsTombstoned(Form, Tombstones); });
		}

		// The session dies with the mutation below, so nothing reads it past this plan.
		const FGraphDslEditPlan EditPlan = Plan(
			Tombstones.IsEmpty() ? Session.AnnotatedForms : SurvivingBaseline,
			NewForms, Domain.GetInfo(), IsDeterminingKey, Session.bPositionsInText);

		if (EditPlan.bFullReLower)
		{
			TValueOrError<FGraphDslResult, FGraphDslError> Result = BuildFromForms(
				Asset, AssetPath, Scope, Domain, MoveTemp(NewForms), MoveTemp(Tombstones));
			if (bWarnOnRebuild && Result.HasValue() && !EditPlan.FallbackReason.IsEmpty())
			{
				// Surface an otherwise invisible fallback with the shape that caused it.
				Result.GetValue().Warnings.Insert(FString::Printf(
					TEXT("edit took the full-rebuild path: %s"), *EditPlan.FallbackReason), 0);
			}
			return Result;
		}
		return ApplyFastPath(Asset, AssetPath, Scope, Domain, EditPlan, MoveTemp(NewForms), MoveTemp(Tombstones));
	}

	TValueOrError<FGraphDslResult, FGraphDslError> FGraphDslService::RunMutation(
		UObject* Asset, const FString& AssetPath, const FString& Scope, IGraphDslDomain& Domain,
		const TCHAR* ContextPrefix, const FText& Description, bool bUsedFastPath,
		TFunctionRef<bool(TArray<FString>& OutWarnings, bool& bInOutUsedFastPath, FGraphDslError& OutError)> Mutate)
	{
		/** Mutation, domain verification, end hooks, and canonical readback share one transaction.
		 * Early failures roll back before EndMutation(false); readback failures occur after
		 * EndMutation(true) but still roll back the transaction. */
		const FString TransactionContext = FString::Printf(TEXT("%s_%s_%s"), ContextPrefix, *AssetPath, *FGuid::NewGuid().ToString());
		FGraphDslTransactionScope Transaction(TransactionContext, Description);

		Asset->Modify();
		FGraphDslMutationGuard Guard(Domain, Asset, Scope);

		TArray<FString> Warnings;
		FGraphDslError Error;
		if (!Mutate(Warnings, bUsedFastPath, Error))
		{
			if (!Transaction.Abort())
			{
				AppendUnverifiedRollback(Error);
			}
			Guard.Complete(false);
			return MakeError(MoveTemp(Error));
		}

		if (!Domain.VerifyAfterMutation(Asset, Scope, Error))
		{
			if (!Transaction.Abort())
			{
				AppendUnverifiedRollback(Error);
			}
			Guard.Complete(false);
			return MakeError(MoveTemp(Error));
		}

		Guard.Complete(true);

		FGraphDslResult Result;
		if (!FinishBuild(Asset, AssetPath, Scope, Domain, MoveTemp(Warnings), bUsedFastPath, Result, Error))
		{
			if (!Transaction.Abort())
			{
				AppendUnverifiedRollback(Error);
			}
			return MakeError(MoveTemp(Error));
		}

		Transaction.Commit();
		return MakeValue(MoveTemp(Result));
	}

	TValueOrError<FGraphDslResult, FGraphDslError> FGraphDslService::BuildFromForms(
		UObject* Asset, const FString& AssetPath, const FString& Scope, IGraphDslDomain& Domain,
		TArray<FDslForm> Forms, TArray<FGraphDslTombstone> Tombstones)
	{
		FGraphDslError PrepareError;
		if (!PrepareFormsForLower(Domain.GetInfo(), Forms, PrepareError))
		{
			return MakeError(MoveTemp(PrepareError));
		}

		return RunMutation(Asset, AssetPath, Scope, Domain,
			TEXT("GraphDslWrite"), FText::Format(LOCTEXT("WriteTransaction", "Graph DSL write: {0}"), FText::FromString(AssetPath)),
			/*bUsedFastPath*/ false,
			[&](TArray<FString>& OutWarnings, bool&, FGraphDslError& OutError) -> bool
			{
				// Delete first so Lower can validate the final graph.
				return DeleteTombstonedEntries(Domain, Asset, Scope, Tombstones, OutWarnings, OutError)
					&& Domain.Lower(Asset, Scope, Forms, OutWarnings, OutError);
			});
	}

	TValueOrError<FGraphDslResult, FGraphDslError> FGraphDslService::ApplyFastPath(
		UObject* Asset, const FString& AssetPath, const FString& Scope, IGraphDslDomain& Domain,
		const FGraphDslEditPlan& EditPlan, TArray<FDslForm> NewForms, TArray<FGraphDslTombstone> Tombstones)
	{
		int32 EntryFallbacks = 0;
		TValueOrError<FGraphDslResult, FGraphDslError> Result = RunMutation(Asset, AssetPath, Scope, Domain,
			TEXT("GraphDslEdit"), FText::Format(LOCTEXT("EditTransaction", "Graph DSL edit: {0}"), FText::FromString(AssetPath)),
			/*bUsedFastPath*/ true,
			[&](TArray<FString>& OutWarnings, bool& bInOutUsedFastPath, FGraphDslError& OutError) -> bool
			{
				// The plan excludes tombstoned entries, so deleting them first leaves its deltas valid.
				if (!DeleteTombstonedEntries(Domain, Asset, Scope, Tombstones, OutWarnings, OutError))
				{
					return false;
				}

				// Prepare lazily but identically for entry and document rebuilds.
				bool bFormsPrepared = false;
				auto PrepareForms = [&]() -> bool
				{
					if (!bFormsPrepared)
					{
						if (!PrepareFormsForLower(Domain.GetInfo(), NewForms, OutError))
						{
							return false;
						}
						bFormsPrepared = true;
					}
					return true;
				};

				// In-place escalation remains in the current transaction and reports its reason.
				auto EscalateToFullLower = [&](const FString& Reason) -> bool
				{
					bInOutUsedFastPath = false;
					// A full rebuild recreates warnings from any earlier entry rebuilds.
					OutWarnings.Reset();
					if (!PrepareForms())
					{
						return false;
					}
					if (!Domain.Lower(Asset, Scope, NewForms, OutWarnings, OutError))
					{
						return false;
					}
					OutWarnings.Insert(FString::Printf(TEXT("edit took the full-rebuild path: %s"), *Reason), 0);
					return true;
				};

				// All creates precede connects, so created IDs are available before reference resolution.
				TMap<FDslName, FString> CreatedIds;
				TMap<FString, FString> RenamedIds;

				// Entry names are case-sensitive. A name shared across heads is ambiguous and must escalate.
				auto FindEntryForm = [&](const FString& Entry) -> const FDslForm*
				{
					const FGraphDslDomainInfo& Info = Domain.GetInfo();
					const FDslForm* EntryForm = nullptr;
					bool bAmbiguous = false;
					for (const FDslForm& Form : NewForms)
					{
						const FString Head = Form.Head();
						if (Info.ContainerHeads.Contains(Head)
							&& Form.Items.Num() >= 2 && Form.Items[1].Kind == EDslFormKind::Symbol
							&& Form.Items[1].StringValue.Equals(Entry, ESearchCase::CaseSensitive))
						{
							bAmbiguous = (EntryForm != nullptr);
							EntryForm = &Form;
						}
					}
					return bAmbiguous ? nullptr : EntryForm;
				};

				for (const FGraphDslDelta& Delta : EditPlan.Deltas)
				{
					// Prefer rebuilding one entry; unsupported domains rebuild the whole document.
					if (Delta.Kind == EGraphDslDeltaKind::ReLowerEntry)
					{
						const FDslForm* EntryForm = nullptr;
						if (!Delta.Entry.IsEmpty())
						{
							if (!PrepareForms())
							{
								return false;
							}
							EntryForm = FindEntryForm(Delta.Entry);
						}
						if (EntryForm != nullptr)
						{
							const FGraphDslOpContext Ctx{ Scope, Delta.Entry, Delta.EntryHead };
							FGraphDslError EntryError;
							if (Delta.bMatchUndecided)
							{
								++EntryFallbacks;
							}
							if (!Delta.StatementMatches.IsEmpty())
							{
								const EGraphDslOpResult MatchedResult = Domain.LowerEntryMatched(
									Asset, Ctx, Delta.Form, *EntryForm, Delta.StatementMatches, OutWarnings, EntryError);
								if (MatchedResult == EGraphDslOpResult::Succeeded)
								{
									continue;
								}
								if (MatchedResult == EGraphDslOpResult::Failed)
								{
									OutError = MoveTemp(EntryError);
									return false;
								}
							}
							const EGraphDslOpResult EntryResult = Domain.LowerEntry(Asset, Ctx, *EntryForm, OutWarnings, EntryError);
							if (EntryResult == EGraphDslOpResult::Succeeded)
							{
								continue;
							}
							if (EntryResult == EGraphDslOpResult::Failed)
							{
								OutError = MoveTemp(EntryError);
								return false;
							}
						}
						if (!EscalateToFullLower(!Delta.Text.IsEmpty()
							? Delta.Text
							: FString::Printf(
								TEXT("entry '%s' changed in a way granular ops cannot express (line %d)"),
								*Delta.Entry, Delta.Line)))
						{
							return false;
						}
						break;
					}

					FGraphDslError OpError;
					const EGraphDslOpResult OpResult = ApplyDelta(Asset, Scope, Domain, Delta, CreatedIds, RenamedIds, OpError);
					if (OpResult == EGraphDslOpResult::NotImplemented)
					{
						if (!EscalateToFullLower(FString::Printf(
							TEXT("the domain has no granular %s for '%s' (line %d)"),
							DeltaKindName(Delta.Kind), *DeltaWhere(Delta), Delta.Line)))
						{
							return false;
						}
						break;
					}
					if (OpResult == EGraphDslOpResult::Failed)
					{
						const FString Prefix = FString::Printf(TEXT("fast-path %s on '%s' (line %d) failed: "),
							DeltaKindName(Delta.Kind), *DeltaWhere(Delta), Delta.Line);
						if (OpError.Items.Num() == 0)
						{
							OpError.Items.Add(FGraphDslErrorItem{ ErrorCodes::InternalInvariant, Prefix, DeltaWhere(Delta), Delta.Line });
						}
						else
						{
							OpError.Items[0].Message = Prefix + OpError.Items[0].Message;
						}
						OutError = MoveTemp(OpError);
						return false;
					}
				}

				// Reconcile after IDs and positions settle; a complete rebuild already replaced the boxes.
				for (const FGraphDslEntryReconcile& Reconcile : EditPlan.Reconciles)
				{
					if (!bInOutUsedFastPath)
					{
						break;
					}
					if (!PrepareForms())
					{
						return false;
					}

					// Copy the region so ID stamping cannot affect a later complete rebuild.
					TArray<FDslForm> RegionForms;
					if (!Reconcile.Entry.IsEmpty())
					{
						const FDslForm* EntryForm = FindEntryForm(Reconcile.Entry);
						if (EntryForm == nullptr)
						{
							if (!EscalateToFullLower(FString::Printf(
								TEXT("%s (entry '%s' could not be resolved for the box reconcile)"),
								*Reconcile.Reason, *Reconcile.Entry)))
							{
								return false;
							}
							break;
						}
						RegionForms.Add(*EntryForm);
					}
					else
					{
						RegionForms = NewForms;
					}

					// Stamp reconciled forms with the same live-ID substitutions used by ApplyDelta.
					auto ResolveReconcileRef = [&](const FGraphDslNodeRef& Ref) -> FString
					{
						if (Ref.bIsCreatedName)
						{
							const FDslName Key(FString::Printf(TEXT("%s\x1f%s\x1f%s"), *Reconcile.EntryHead, *Reconcile.Entry, *Ref.Value));
							if (const FString* Id = CreatedIds.Find(Key))
							{
								return *Id;
							}
							/** A whole-document reconcile has no entry to scope the key by; fall back to
							 * matching on bind name alone. */
							if (Reconcile.Entry.IsEmpty())
							{
								const FString Suffix = FString::Printf(TEXT("\x1f%s"), *Ref.Value);
								for (const TPair<FDslName, FString>& Candidate : CreatedIds)
								{
									if (Candidate.Key.Value.EndsWith(Suffix, ESearchCase::CaseSensitive))
									{
										return Candidate.Value;
									}
								}
							}
							return FString();
						}
						const FString* Renamed = RenamedIds.Find(Ref.Value);
						return Renamed != nullptr ? *Renamed : Ref.Value;
					};
					auto StampBinds = [&](FDslForm& Form)
					{
						for (FDslForm& Item : Form.Items)
						{
							if (Item.Kind == EDslFormKind::List
								&& Item.Head().Equals(TEXT("bind"), ESearchCase::CaseSensitive)
								&& Item.Items.Num() >= 2 && Item.Items[1].Kind == EDslFormKind::Symbol)
							{
								if (const FGraphDslNodeRef* Ref = Reconcile.BindRefs.Find(Item.Items[1].StringValue))
								{
									Item.InternalNodeId = ResolveReconcileRef(*Ref);
								}
							}
						}
					};
					if (!Reconcile.Entry.IsEmpty())
					{
						StampBinds(RegionForms[0]);
					}
					else
					{
						for (FDslForm& Form : RegionForms)
						{
							if (Form.Kind == EDslFormKind::List
								&& Form.Head().Equals(TEXT("bind"), ESearchCase::CaseSensitive)
								&& Form.Items.Num() >= 2 && Form.Items[1].Kind == EDslFormKind::Symbol)
							{
								if (const FGraphDslNodeRef* Ref = Reconcile.BindRefs.Find(Form.Items[1].StringValue))
								{
									Form.InternalNodeId = ResolveReconcileRef(*Ref);
								}
							}
						}
					}

					const FGraphDslOpContext Ctx{ Scope, Reconcile.Entry, Reconcile.EntryHead };
					FGraphDslError ReconcileError;
					const EGraphDslOpResult ReconcileResult = Domain.ReconcileCommentBoxes(Asset, Ctx, RegionForms, ReconcileError);
					if (ReconcileResult == EGraphDslOpResult::Failed)
					{
						const FString Prefix = FString::Printf(TEXT("fast-path comment-box reconcile on '%s' (line %d) failed: "),
							Reconcile.Entry.IsEmpty() ? TEXT("document") : *Reconcile.Entry, Reconcile.Line);
						if (ReconcileError.Items.Num() == 0)
						{
							ReconcileError.Items.Add(FGraphDslErrorItem{ ErrorCodes::InternalInvariant, Prefix, Reconcile.Entry, Reconcile.Line });
						}
						else
						{
							ReconcileError.Items[0].Message = Prefix + ReconcileError.Items[0].Message;
						}
						OutError = MoveTemp(ReconcileError);
						return false;
					}
					if (ReconcileResult == EGraphDslOpResult::NotImplemented)
					{
						if (!EscalateToFullLower(FString::Printf(
							TEXT("%s (no granular comment-box reconcile applied)"), *Reconcile.Reason)))
						{
							return false;
						}
						break;
					}
				}

				// Drain once on success; rollback paths discard the accumulated warnings.
				Domain.TakeMutationWarnings(Asset, OutWarnings);
				return true;
			});
		if (Result.HasValue())
		{
			Result.GetValue().EntryFallbacks = EntryFallbacks;
		}
		return Result;
	}

	bool FGraphDslService::FinishBuild(
		UObject* Asset, const FString& AssetPath, const FString& Scope, IGraphDslDomain& Domain,
		TArray<FString> Warnings, bool bUsedFastPath, FGraphDslResult& OutResult, FGraphDslError& OutError)
	{
		// Re-raise before commit; mutation results never include positions.
		FRaisedDocument Doc;
		if (!RaiseCanonical(Domain, Asset, Scope, /*bKeepPositionsInText*/ false, Doc, OutError))
		{
			return false;
		}

		OutResult.Dsl = Doc.Dsl;
		OutResult.Revision = Doc.Revision;
		OutResult.Warnings = MoveTemp(Warnings);
		OutResult.bUsedFastPath = bUsedFastPath;

		Sessions.InvalidateAsset(AssetPath);
		RecordSession(Sessions, AssetPath, Scope, Domain, Asset, MoveTemp(Doc));

		return true;
	}

	TValueOrError<FString, FGraphDslError> FGraphDslService::NodeSchema(IGraphDslDomain& Domain, const FString& AssetPath, const FString& NodeType)
	{
		if (NodeType.IsEmpty())
		{
			return MakeError(FGraphDslError::Make(ErrorCodes::MissingNodeType, EGraphDslErrorKind::BadArgs,
				TEXT("NodeType is empty. Pass a node type spelled the way it appears as a call head in DSL text.")));
		}
		FGraphDslError LoadError;
		UObject* Asset = LoadAsset(AssetPath, LoadError);
		if (Asset == nullptr)
		{
			return MakeError(MoveTemp(LoadError));
		}
		// Decode optional backticks before consulting the domain's node catalog.
		FGraphDslNodeSchema Schema;
		FGraphDslError Error;
		if (!Domain.GetNodeSchema(Asset, Names::DecodeSegment(NodeType), Schema, Error))
		{
			return MakeError(MoveTemp(Error));
		}
		return MakeValue(MoveTemp(Schema.SchemaDslText));
	}

	bool ExtractTombstones(
		TArray<FDslForm>& Forms, const FGraphDslDomainInfo& Info,
		TArray<FGraphDslTombstone>& OutTombstones, FGraphDslError& OutError)
	{
		auto IsDeleteSymbol = [](const FDslForm& Item)
		{
			return Item.Kind == EDslFormKind::Symbol && Item.IsMetaKeyword()
				&& Item.MetaName().Equals(TEXT("delete"), ESearchCase::IgnoreCase);
		};
		auto ContainsDelete = [&IsDeleteSymbol](const FDslForm& Form)
		{
			for (const FDslForm& Item : Form.Items)
			{
				if (IsDeleteSymbol(Item))
				{
					return true;
				}
			}
			return false;
		};
		// Tombstones use declared head spelling and case-folded entry names, matching domain identity.
		auto FindContainerHead = [&Info](const FString& Head) -> const FString*
		{
			for (const FString& Container : Info.ContainerHeads)
			{
				if (Container.Equals(Head, ESearchCase::IgnoreCase))
				{
					return &Container;
				}
			}
			return nullptr;
		};

		TSet<FString> Seen; // "canonical head\nlowered name"; duplicates fold to one
		for (int32 Index = Forms.Num() - 1; Index >= 0; --Index)
		{
			const FDslForm& Form = Forms[Index];
			const FString* CanonicalHead = nullptr;
			if (Form.Kind != EDslFormKind::List || Form.Items.IsEmpty()
				|| Form.Items[0].Kind != EDslFormKind::Symbol
				|| (CanonicalHead = FindContainerHead(Form.Items[0].StringValue)) == nullptr
				|| !ContainsDelete(Form))
			{
				continue;
			}
			FGraphDslTombstone Tombstone;
			Tombstone.Head = *CanonicalHead;
			Tombstone.Line = Form.Line;
			if (Form.Items.Num() != 3
				|| !Forms::TryNameText(Form.Items[1], Tombstone.Name)
				|| !IsDeleteSymbol(Form.Items[2]))
			{
				OutError = FGraphDslError::Make(ErrorCodes::MalformedDeleteTombstone, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("a deletion tombstone is exactly (%s Name :!delete); it takes no body or other arguments."),
					*Tombstone.Head), FString(), Form.Line);
				return false;
			}
			const FString Key = Tombstone.Head + TEXT("\n") + Tombstone.Name.ToLower();
			if (!Seen.Contains(Key))
			{
				Seen.Add(Key);
				OutTombstones.Insert(MoveTemp(Tombstone), 0); // keep document order (reverse walk)
			}
			Forms.RemoveAt(Index);
		}

		// A dialect that opts in takes a nested (Head :!delete) statement itself.
		auto IsStatementDelete = [&Info, &IsDeleteSymbol](const FDslForm& Item)
		{
			return Info.bStatementDeleteForms && Item.Kind == EDslFormKind::List && Item.Items.Num() == 2
				&& Item.Items[0].Kind == EDslFormKind::Symbol && IsDeleteSymbol(Item.Items[1]);
		};

		// Reject contradictions and any :!delete that a dialect would otherwise drop silently.
		TFunction<bool(const FDslForm&)> RejectStray = [&](const FDslForm& Form) -> bool
		{
			for (const FDslForm& Item : Form.Items)
			{
				if (IsDeleteSymbol(Item))
				{
					OutError = FGraphDslError::Make(ErrorCodes::MalformedDeleteTombstone, EGraphDslErrorKind::BadArgs, Info.bStatementDeleteForms
						? FString::Printf(
							TEXT(":!delete is either a top-level entry tombstone, (head Name :!delete), or a statement of exactly (Head :!delete) with nothing else in it (near line %d)."),
							Form.Line)
						: FString::Printf(
							TEXT(":!delete marks a top-level entry for deletion; write it as its own (head Name :!delete) form at top level (near line %d)."),
							Form.Line));
					return false;
				}
				if (IsStatementDelete(Item))
				{
					continue;
				}
				if ((Item.Kind == EDslFormKind::List || Item.Kind == EDslFormKind::Array) && !RejectStray(Item))
				{
					return false;
				}
			}
			return true;
		};
		for (const FDslForm& Form : Forms)
		{
			FString Name;
			const FString* CanonicalHead = Form.Kind == EDslFormKind::List && Form.Items.Num() >= 2
				&& Form.Items[0].Kind == EDslFormKind::Symbol
				? FindContainerHead(Form.Items[0].StringValue) : nullptr;
			if (CanonicalHead
				&& Forms::TryNameText(Form.Items[1], Name)
				&& Seen.Contains(*CanonicalHead + TEXT("\n") + Name.ToLower()))
			{
				OutError = FGraphDslError::Make(ErrorCodes::DeleteConflictsWithEntry, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(%s %s ...) and (%s %s :!delete) cannot both appear in one document; keep the entry or delete it."),
					**CanonicalHead, *Name, **CanonicalHead, *Name), Name, Form.Line);
				return false;
			}
			// The recursive item scan cannot see a bare top-level token.
			if (IsDeleteSymbol(Form))
			{
				OutError = FGraphDslError::Make(ErrorCodes::MalformedDeleteTombstone, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT(":!delete marks a top-level entry for deletion; write it as its own (head Name :!delete) form at top level (near line %d)."),
					Form.Line));
				return false;
			}
			if (!RejectStray(Form))
			{
				return false;
			}
		}
		return true;
	}
}

#undef LOCTEXT_NAMESPACE
