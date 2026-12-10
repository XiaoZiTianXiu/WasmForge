// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/DslParser.h"

#include "GraphDsl/DslAtomClassify.h"

namespace UE::GraphDsl
{
	namespace
	{
		struct FToken
		{
			enum class EType : uint8
			{
				OpenParen,
				CloseParen,
				OpenBracket,
				CloseBracket,
				Symbol,
				String,
				Int,
				Float,
				Bool,
				Comment,
			};

			EType Type = EType::Symbol;
			FString Text;
			int64 IntValue = 0;
			double FloatValue = 0.0;
			bool bBoolValue = false;
			// For comments, true when only whitespace preceded ';' on its line.
			bool bOwnLineComment = false;
			// Set for a backtick-delimited symbol, which spells a graph-owned name.
			bool bExternalName = false;
			int32 Line = 0;
			int32 Column = 0;
		};

		// Incremental position tracker with a rescan fallback for out-of-order queries.
		struct FLineCursor
		{
			FStringView Source;
			int32 Position = 0;
			int32 Line = 1;
			int32 LineStart = 0;

			explicit FLineCursor(FStringView InSource) : Source(InSource) {}

			void Locate(int32 TargetPosition, int32& OutLine, int32& OutColumn)
			{
				if (TargetPosition < Position)
				{
					Position = 0;
					Line = 1;
					LineStart = 0;
				}
				while (Position < TargetPosition && Position < Source.Len())
				{
					if (Source[Position] == TEXT('\n'))
					{
						++Line;
						LineStart = Position + 1;
					}
					++Position;
				}
				OutLine = Line;
				OutColumn = TargetPosition - LineStart + 1;
			}
		};

		bool IsWhitespace(TCHAR Char)
		{
			return Char == TEXT(' ') || Char == TEXT('\t') || Char == TEXT('\n') || Char == TEXT('\r');
		}

		/** Reads a backtick-delimited name. Backslash escapes a backtick or another backslash; all other
		 * characters are preserved. OutEnd receives the position after the closing delimiter. */
		bool ReadQuotedName(FStringView Source, int32 OpenIndex, FString& OutName, int32& OutEnd)
		{
			const int32 Length = Source.Len();
			int32 Cursor = OpenIndex + 1;
			while (Cursor < Length && Source[Cursor] != TEXT('`'))
			{
				if (Source[Cursor] == TEXT('\\'))
				{
					++Cursor;
				}
				++Cursor;
			}
			if (Cursor >= Length)
			{
				return false;
			}
			OutName = FString(Source.SubStr(OpenIndex + 1, Cursor - (OpenIndex + 1)))
						  .Replace(TEXT("\\`"), TEXT("`"))
						  .Replace(TEXT("\\\\"), TEXT("\\"));
			OutEnd = Cursor + 1;
			return true;
		}

		bool Tokenize(FStringView Source, TArray<FToken>& OutTokens, FDslParseError& OutError)
		{
			const int32 Length = Source.Len();
			int32 Index = 0;
			bool bLineHasContent = false;
			FLineCursor LineCursor(Source);

			auto SetError = [&LineCursor, &OutError](int32 Position, const FString& Token, const FString& Message)
			{
				LineCursor.Locate(Position, OutError.Line, OutError.Column);
				OutError.Token = Token;
				OutError.Message = Message;
			};

			while (Index < Length)
			{
				const TCHAR Char = Source[Index];
				if (Char == TEXT(';'))
				{
					const int32 Start = Index + 1;
					int32 End = Start;
					while (End < Length && Source[End] != TEXT('\n'))
					{
						++End;
					}
					FToken Token;
					Token.Type = FToken::EType::Comment;
					Token.Text = FString(Source.SubStr(Start, End - Start)).TrimStartAndEnd();
					Token.bOwnLineComment = !bLineHasContent;
					LineCursor.Locate(Index, Token.Line, Token.Column);
					OutTokens.Add(MoveTemp(Token));
					Index = End;
				}
				else if (Char == TEXT('(') || Char == TEXT(')') || Char == TEXT('[') || Char == TEXT(']'))
				{
					FToken Token;
					Token.Type = Char == TEXT('(') ? FToken::EType::OpenParen
								: Char == TEXT(')') ? FToken::EType::CloseParen
								: Char == TEXT('[') ? FToken::EType::OpenBracket
													: FToken::EType::CloseBracket;
					Token.Text = FString::ChrN(1, Char);
					LineCursor.Locate(Index, Token.Line, Token.Column);
					OutTokens.Add(MoveTemp(Token));
					++Index;
					bLineHasContent = true;
				}
				else if (Char == TEXT('"'))
				{
					const int32 StringStart = Index;
					int32 Cursor = Index + 1;
					while (Cursor < Length && Source[Cursor] != TEXT('"'))
					{
						if (Source[Cursor] == TEXT('\\'))
						{
							++Cursor;
						}
						++Cursor;
					}
					if (Cursor >= Length)
					{
						SetError(StringStart, TEXT("\""), TEXT("unterminated string literal"));
						return false;
					}
					FToken Token;
					Token.Type = FToken::EType::String;
					Token.Text = FString(Source.SubStr(StringStart + 1, Cursor - (StringStart + 1)))
									 .Replace(TEXT("\\\""), TEXT("\""))
									 .Replace(TEXT("\\\\"), TEXT("\\"));
					LineCursor.Locate(StringStart, Token.Line, Token.Column);
					OutTokens.Add(MoveTemp(Token));
					Index = Cursor + 1;
					bLineHasContent = true;
				}
				else if (Char == TEXT('`'))
				{
					/** IsKeyword derives from StringValue, so a delimited name beginning with ':' has
					 * the same form and keyword semantics as a delimited keyword body. */
					FString Name;
					int32 End = 0;
					if (!ReadQuotedName(Source, Index, Name, End))
					{
						SetError(Index, TEXT("`"), TEXT("unterminated backtick-delimited name"));
						return false;
					}
					FToken Token;
					Token.Type = FToken::EType::Symbol;
					Token.Text = MoveTemp(Name);
					Token.bExternalName = true;
					LineCursor.Locate(Index, Token.Line, Token.Column);
					OutTokens.Add(MoveTemp(Token));
					Index = End;
					bLineHasContent = true;
				}
				else if (IsWhitespace(Char))
				{
					if (Char == TEXT('\n'))
					{
						bLineHasContent = false;
					}
					++Index;
				}
				else
				{
					bLineHasContent = true;
					const int32 AtomStart = Index;
					int32 Cursor = Index;
					while (Cursor < Length)
					{
						const TCHAR Inner = Source[Cursor];
						if (IsWhitespace(Inner) || Inner == TEXT(';') || Inner == TEXT('"') || Inner == TEXT('`'))
						{
							break;
						}
						if (Inner == TEXT(')') || Inner == TEXT('[') || Inner == TEXT(']'))
						{
							break;
						}
						if (Inner == TEXT('('))
						{
							// Consume a balanced (...) run as part of this symbol, e.g. Equal(==).
							int32 Depth = 0;
							while (Cursor < Length)
							{
								if (Source[Cursor] == TEXT('('))
								{
									++Depth;
								}
								else if (Source[Cursor] == TEXT(')'))
								{
									--Depth;
									if (Depth == 0)
									{
										++Cursor;
										break;
									}
								}
								++Cursor;
							}
							break;
						}
						++Cursor;
					}
					FString Atom(Source.SubStr(AtomStart, Cursor - AtomStart));
					Index = Cursor;

					/** A graph-owned keyword keeps ':' or ':!' outside the backticks, for example
					 * :`Array Element`, so it retains keyword semantics. */
					if ((Atom == TEXT(":") || Atom == TEXT(":!")) && Index < Length && Source[Index] == TEXT('`'))
					{
						FString Name;
						int32 End = 0;
						if (!ReadQuotedName(Source, Index, Name, End))
						{
							SetError(Index, TEXT("`"), TEXT("unterminated backtick-delimited name"));
							return false;
						}
						FToken Token;
						Token.Type = FToken::EType::Symbol;
						Token.Text = Atom + Name;
						Token.bExternalName = true;
						LineCursor.Locate(AtomStart, Token.Line, Token.Column);
						OutTokens.Add(MoveTemp(Token));
						Index = End;
						continue;
					}

					FToken Token;
					LineCursor.Locate(AtomStart, Token.Line, Token.Column);
					Token.Text = Atom;

					/** Classify with the logic the formatter also uses (DslAtomClassify.h), so a
					 * symbol can never be emitted in a form that re-tokenizes to a different kind. */
					bool bBoolValue = false;
					int64 IntValue = 0;
					double FloatValue = 0.0;
					if (Atoms::ClassifyBool(Atom, bBoolValue))
					{
						Token.Type = FToken::EType::Bool;
						Token.bBoolValue = bBoolValue;
					}
					else if (Atoms::ClassifyInt(Atom, IntValue))
					{
						Token.Type = FToken::EType::Int;
						Token.IntValue = IntValue;
					}
					else if (Atoms::ClassifyFloat(Atom, FloatValue))
					{
						Token.Type = FToken::EType::Float;
						Token.FloatValue = FloatValue;
					}
					else
					{
						Token.Type = FToken::EType::Symbol;
					}
					OutTokens.Add(MoveTemp(Token));
				}
			}
			return true;
		}

		class FFormReader
		{
		public:
			FFormReader(const TArray<FToken>& InTokens, TArray<FDslDanglingComment>* InDangling)
				: Tokens(InTokens)
				, Dangling(InDangling)
			{
			}

			bool ReadTopLevel(TArray<FDslForm>& OutForms, FDslParseError& OutError)
			{
				while (Position < Tokens.Num())
				{
					bool bProduced = false;
					if (!ReadFormWithComments(OutForms, bProduced, OutError))
					{
						return false;
					}
					if (!bProduced)
					{
						if (Position < Tokens.Num())
						{
							const FToken& Token = Tokens[Position];
							SetErrorAtToken(Token, FString::Printf(TEXT("Unexpected %s"), *Token.Text), OutError);
							return false;
						}
						break;
					}
				}
				return true;
			}

		private:
			// A dangling leading-comment group produces no form and leaves a closer for its caller.
			bool ReadFormWithComments(TArray<FDslForm>& OutForms, bool& bOutProduced, FDslParseError& OutError)
			{
				bOutProduced = false;
				TArray<FString> LeadingLines;
				int32 FirstCommentLine = 0;
				GatherLeadingComments(LeadingLines, FirstCommentLine);

				if (Position >= Tokens.Num())
				{
					RecordDangling(MoveTemp(LeadingLines), FirstCommentLine);
					return true;
				}

				const FToken& Token = Tokens[Position];
				if (Token.Type == FToken::EType::CloseParen || Token.Type == FToken::EType::CloseBracket)
				{
					RecordDangling(MoveTemp(LeadingLines), FirstCommentLine);
					return true;
				}

				FDslForm Form;
				if (!ReadForm(Form, OutError))
				{
					return false;
				}
				Form.LeadingCommentLines = MoveTemp(LeadingLines);
				AttachTrailingComment(Form);
				OutForms.Add(MoveTemp(Form));
				bOutProduced = true;
				return true;
			}

			// Merges consecutive leading comments and returns the first source line.
			void GatherLeadingComments(TArray<FString>& OutLines, int32& OutFirstLine)
			{
				// A non-own-line first token is leading only when no form preceded it.
				while (Position < Tokens.Num() && Tokens[Position].Type == FToken::EType::Comment)
				{
					if (OutLines.IsEmpty())
					{
						OutFirstLine = Tokens[Position].Line;
					}
					OutLines.Add(Tokens[Position].Text);
					++Position;
				}
			}

			void RecordDangling(TArray<FString>&& Lines, int32 FirstLine)
			{
				if (Dangling != nullptr && !Lines.IsEmpty())
				{
					FDslDanglingComment Dropped;
					Dropped.Line = FirstLine;
					Dropped.Lines = MoveTemp(Lines);
					Dangling->Add(MoveTemp(Dropped));
				}
			}

			void AttachTrailingComment(FDslForm& Form)
			{
				if (Position < Tokens.Num()
					&& Tokens[Position].Type == FToken::EType::Comment
					&& !Tokens[Position].bOwnLineComment)
				{
					Form.TrailingComment = Tokens[Position].Text;
					++Position;
				}
			}

			bool ReadForm(FDslForm& OutForm, FDslParseError& OutError)
			{
				const FToken& Token = Tokens[Position];
				switch (Token.Type)
				{
				case FToken::EType::OpenParen:
					return ReadSequence(FToken::EType::CloseParen, EDslFormKind::List, Token, OutForm, OutError);
				case FToken::EType::OpenBracket:
					return ReadSequence(FToken::EType::CloseBracket, EDslFormKind::Array, Token, OutForm, OutError);
				case FToken::EType::Symbol:
					OutForm = Token.bExternalName ? FDslForm::MakeExternalName(Token.Text)
												  : FDslForm::MakeSymbol(Token.Text);
					break;
				case FToken::EType::String:
					OutForm = FDslForm::MakeString(Token.Text);
					break;
				case FToken::EType::Int:
					OutForm = FDslForm::MakeInt(Token.IntValue);
					break;
				case FToken::EType::Float:
					OutForm = FDslForm::MakeFloat(Token.FloatValue);
					break;
				case FToken::EType::Bool:
					OutForm = FDslForm::MakeBool(Token.bBoolValue);
					break;
				default:
					SetErrorAtToken(Token, FString::Printf(TEXT("Unexpected %s"), *Token.Text), OutError);
					return false;
				}
				OutForm.Line = Token.Line;
				OutForm.Column = Token.Column;
				++Position;
				return true;
			}

			/** Limits parser recursion and also bounds later recursive passes, because no successfully
			 * parsed form tree can exceed this depth. */
			static constexpr int32 MaxNestingDepth = 256;

			bool ReadSequence(FToken::EType Closer, EDslFormKind Kind, const FToken& OpenToken,
							   FDslForm& OutForm, FDslParseError& OutError)
			{
				const int32 OpenLine = OpenToken.Line;
				const int32 OpenColumn = OpenToken.Column;
				++Position; // consume opener

				if (++Depth > MaxNestingDepth)
				{
					OutError.Line = OpenLine;
					OutError.Column = OpenColumn;
					OutError.Token = Kind == EDslFormKind::Array ? TEXT("[") : TEXT("(");
					OutError.Message = FString::Printf(TEXT("Nesting too deep (over %d levels)"), MaxNestingDepth);
					--Depth;
					return false;
				}
				const bool bResult = ReadSequenceBody(Closer, Kind, OpenLine, OpenColumn, OutForm, OutError);
				--Depth;
				return bResult;
			}

			bool ReadSequenceBody(FToken::EType Closer, EDslFormKind Kind, int32 OpenLine, int32 OpenColumn,
								   FDslForm& OutForm, FDslParseError& OutError)
			{
				TArray<FDslForm> Items;
				while (Position < Tokens.Num())
				{
					if (Tokens[Position].Type == Closer)
					{
						++Position; // consume closer
						OutForm = Kind == EDslFormKind::Array ? FDslForm::MakeArray(MoveTemp(Items))
															  : FDslForm::MakeList(MoveTemp(Items));
						OutForm.Line = OpenLine;
						OutForm.Column = OpenColumn;
						return true;
					}
					const FToken& Inner = Tokens[Position];
					if (Inner.Type == FToken::EType::CloseParen || Inner.Type == FToken::EType::CloseBracket)
					{
						// A mismatched closer (e.g. ']' where ')' expected) is still "unexpected".
						SetErrorAtToken(Inner, FString::Printf(TEXT("Unexpected %s"), *Inner.Text), OutError);
						return false;
					}
					bool bProduced = false;
					if (!ReadFormWithComments(Items, bProduced, OutError))
					{
						return false;
					}
					if (!bProduced)
					{
						continue;
					}
				}

				const FString Message = Kind == EDslFormKind::Array ? TEXT("Unclosed bracket")
																	 : TEXT("Unclosed parenthesis");
				const FString Token = Kind == EDslFormKind::Array ? TEXT("[") : TEXT("(");
				OutError.Line = OpenLine;
				OutError.Column = OpenColumn;
				OutError.Token = Token;
				OutError.Message = Message;
				return false;
			}

			void SetErrorAtToken(const FToken& Token, const FString& Message, FDslParseError& OutError)
			{
				OutError.Line = Token.Line;
				OutError.Column = Token.Column;
				OutError.Token = Token.Text;
				OutError.Message = Message;
			}

			const TArray<FToken>& Tokens;
			TArray<FDslDanglingComment>* Dangling = nullptr;
			int32 Position = 0;
			int32 Depth = 0;
		};
	}

	TValueOrError<TArray<FDslForm>, FDslParseError> FDslParser::Parse(FStringView Source,
		TArray<FDslDanglingComment>* OutDanglingComments)
	{
		TArray<FToken> Tokens;
		FDslParseError Error;
		if (!Tokenize(Source, Tokens, Error))
		{
			return MakeError(MoveTemp(Error));
		}

		FFormReader Reader(Tokens, OutDanglingComments);
		TArray<FDslForm> Forms;
		if (!Reader.ReadTopLevel(Forms, Error))
		{
			return MakeError(MoveTemp(Error));
		}
		return MakeValue(MoveTemp(Forms));
	}
}
