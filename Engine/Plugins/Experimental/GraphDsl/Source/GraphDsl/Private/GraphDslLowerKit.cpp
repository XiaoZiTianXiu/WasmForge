// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/GraphDslLowerKit.h"

#include "GraphDsl/DslFormArgs.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/GraphDslErrorCodes.h"

namespace UE::GraphDsl
{
	FString NameListText(const TArray<FString>& Items)
	{
		return FString::Printf(TEXT("[%s]"), *FString::Join(Items, TEXT(", ")));
	}

	TArray<FString> SplitLines(const FString& Text)
	{
		TArray<FString> Lines;
		int32 Start = 0;
		for (int32 Index = 0; Index <= Text.Len(); ++Index)
		{
			if (Index == Text.Len() || Text[Index] == TEXT('\n'))
			{
				Lines.Add(Text.Mid(Start, Index - Start));
				Start = Index + 1;
			}
		}
		return Lines;
	}

	FString DanglingCommentWarning(const FDslDanglingComment& Dropped)
	{
		return FString::Printf(
			TEXT("comment at line %d has no form below it to attach to and was dropped: %s"),
			Dropped.Line, *FString::Join(Dropped.Lines, TEXT(" / ")));
	}

	void FLowerDiagnostics::Fail(FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message, const FString& Context, int32 Line)
	{
		if (Failed())
		{
			return;
		}
		Error.Kind = Kind;
		Error.Items.Add(FGraphDslErrorItem{ ErrorCode, Message, Context, Line });
	}

	void FLowerDiagnostics::FailWithSchema(FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message, const FString& SchemaText, int32 Line)
	{
		if (Failed())
		{
			return;
		}
		Fail(ErrorCode, Kind, Message, FString(), Line);
		Error.SchemaText = SchemaText;
	}

	void FLowerDiagnostics::AddItem(FName ErrorCode, const FString& Message, const FString& Context, int32 Line)
	{
		if (Failed())
		{
			Error.Items.Add(FGraphDslErrorItem{ ErrorCode, Message, Context, Line });
		}
	}

	void FLowerDiagnostics::WrapForm(const FString& FormText, int32 Line)
	{
		if (!Failed())
		{
			return;
		}
		FGraphDslErrorItem& Item = Error.Items[0];
		if (!Item.Message.Contains(TEXT("\n  in: "), ESearchCase::CaseSensitive))
		{
			Item.Message = FString::Printf(TEXT("%s\n  in: %s"), *Item.Message, *FormText);
		}
		if (Item.Line == 0)
		{
			Item.Line = Line;
		}
	}

	void FLowerDiagnostics::SetContextIfEmpty(const FString& Context)
	{
		if (Failed() && Error.Items[0].Context.IsEmpty())
		{
			Error.Items[0].Context = Context;
		}
	}
}

namespace UE::GraphDsl::Forms
{
	bool PartitionDocuments(const TArray<FDslForm>& Forms, const TArray<FString>& ContainerHeads,
		TArray<FDslDocument>& OutDocuments, FGraphDslError& OutError)
	{
		return PartitionDocuments(Forms, ContainerHeads, [](const FString&, const FString&) { return false; }, OutDocuments, OutError);
	}

	bool PartitionDocuments(const TArray<FDslForm>& Forms, const TArray<FString>& ContainerHeads,
		TFunctionRef<bool(const FString& Head, const FString& Name)> CanRepeat,
		TArray<FDslDocument>& OutDocuments, FGraphDslError& OutError)
	{
		OutDocuments.Reset();
		// The key combines the head with a case-folded name; the value says whether every spelling so far may repeat.
		TMap<FString, bool> Seen;
		for (const FDslForm& Form : Forms)
		{
			const FString Head = Form.Head();
			if (Head.IsEmpty() || !ContainerHeads.Contains(Head))
			{
				// Keep direct domain calls consistent with the service's unknown-head error.
				OutError = FGraphDslError::Make(ErrorCodes::UnknownTopLevelForm, EGraphDslErrorKind::UnknownHead,
					FString::Printf(TEXT("Top-level form '%s' is not a container or entry. Allowed: %s."),
						Head.IsEmpty() ? TEXT("(non-list)") : *Head, *FString::Join(ContainerHeads, TEXT(", "))),
					Head, Form.Line);
				return false;
			}
			FDslDocument Document;
			Document.Head = Head;
			if (Form.Items.Num() < 2)
			{
				OutError = FGraphDslError::Make(ErrorCodes::MissingDocumentName, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("(%s ...) needs a name."), *Head), Head, Form.Line);
				return false;
			}
			// Reject literal and container names instead of naming a document after rendered syntax.
			if (!TryNameText(Form.Items[1], Document.Name))
			{
				OutError = FGraphDslError::Make(ErrorCodes::InvalidDocumentName, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("(%s ...) name must be a name, got: %s"),
						*Head, *DescribeForm(Form.Items[1])),
					Head, Form.Line);
				return false;
			}
			const FString Key = FString::Printf(TEXT("%s\x1f%s"), *Head, *Document.Name.ToLower());
			const bool bCanRepeat = CanRepeat(Head, Document.Name);
			const bool* EarlierCanRepeat = Seen.Find(Key);
			if (EarlierCanRepeat && !(*EarlierCanRepeat && bCanRepeat))
			{
				OutError = FGraphDslError::Make(ErrorCodes::DuplicateDocument, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("duplicate (%s %s ...) form (names compare case-insensitively)."),
						*Head, *Document.Name.Left(128)),
					Document.Name.Left(128), Form.Line);
				return false;
			}
			Seen.Add(Key, bCanRepeat);
			Document.Form = &Form;
			OutDocuments.Add(MoveTemp(Document));
		}
		return true;
	}

	const FDslDocument* MatchScopedDocument(const TArray<FDslDocument>& Documents,
		const FString& Scope, const FString& EntryName, const FString& RequiredHead,
		FGraphDslError& OutError)
	{
		const FString Wanted = RequiredHead.IsEmpty()
			? FString::Printf(TEXT("(%s ...)"), *EntryName)
			: FString::Printf(TEXT("(%s %s ...)"), *RequiredHead, *EntryName);
		if (Documents.Num() != 1)
		{
			TArray<FString> Names;
			for (const FDslDocument& Document : Documents)
			{
				Names.Add(Document.Name);
			}
			OutError = FGraphDslError::Make(ErrorCodes::ScopedWriteNotSingle, EGraphDslErrorKind::BadArgs,
				FString::Printf(TEXT("A write scoped to \"%s\" must contain exactly the one document %s; got: %s"),
					*Scope, *Wanted, *NameListText(Names)),
				FString(), Documents.IsEmpty() ? 0 : Documents[0].Form->Line);
			return nullptr;
		}
		const FDslDocument& Document = Documents[0];
		if (!RequiredHead.IsEmpty() && !Document.Head.Equals(RequiredHead, ESearchCase::CaseSensitive))
		{
			OutError = FGraphDslError::Make(ErrorCodes::ScopedWriteWrongHead, EGraphDslErrorKind::BadArgs,
				FString::Printf(TEXT("A write scoped to \"%s\" takes a single %s document, not a (%s ...) form."),
					*Scope, *Wanted, *Document.Head),
				Document.Head, Document.Form->Line);
			return nullptr;
		}
		if (!Names::EqualsNoCase(Document.Name, EntryName))
		{
			OutError = FGraphDslError::Make(ErrorCodes::ScopedWriteRenamed, EGraphDslErrorKind::BadArgs,
				FString::Printf(TEXT("the (%s %s ...) document does not match the scope's document \"%s\" (a scoped write cannot rename)."),
					*Document.Head, *Document.Name.Left(128), *EntryName),
				Document.Name.Left(128), Document.Form->Line);
			return nullptr;
		}
		return &Document;
	}
}
