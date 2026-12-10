// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolUtils.h"
#include "ModelContextProtocolTestUtilities.h"
#include "Misc/AutomationTest.h"
#include "Containers/StringConv.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FModelContextProtocolUtilsTests, "AIAssistant.ModelContextProtocol.Utils", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolUtilsTests)

void FModelContextProtocolUtilsTests::Define()
{
	using namespace UE::ModelContextProtocol;

	Describe("ParseJsonRpcResponse", [this]()
	{
		It("keeps an SSE prefix inside ordinary JSON content", [this]()
		{
			class FTestResponse : public IHttpResponse
			{
			public:
				FString Body;
				FString ContentType;
				TArray<uint8> Content;
				virtual const FString& GetURL() const override { return Body; }
				virtual const FString& GetEffectiveURL() const override { return Body; }
				virtual EHttpRequestStatus::Type GetStatus() const override { return EHttpRequestStatus::Succeeded; }
				virtual EHttpFailureReason GetFailureReason() const override { return EHttpFailureReason::None; }
				virtual FString GetURLParameter(const FString& ParameterName) const override { return FString(); }
				virtual FString GetHeader(const FString& HeaderName) const override { return HeaderName.Equals(TEXT("Content-Type"), ESearchCase::IgnoreCase) ? ContentType : FString(); }
				virtual TArray<FString> GetAllHeaders() const override { return {}; }
				virtual FString GetContentType() const override { return ContentType; }
				virtual uint64 GetContentLength() const override { return Content.Num(); }
				virtual const TArray<uint8>& GetContent() const override { return Content; }
				virtual TArray<uint8> TakeContent() override { return MoveTemp(Content); }
				virtual int32 GetResponseCode() const override { return 200; }
				virtual FString GetContentAsString() const override { return Body; }
				virtual FUtf8StringView GetContentAsUtf8StringView() const override { return {}; }
			};
			const FString Json = TEXT("{\"jsonrpc\":\"2.0\",\"result\":{\"description\":\"data: ordinary JSON\"}}");
			for (const bool bEventStream : {false, true})
			{
				const TSharedRef<FTestResponse> Response = MakeShared<FTestResponse>();
				Response->ContentType = bEventStream ? TEXT("text/event-stream; charset=utf-8") : TEXT("application/json");
				Response->Body = bEventStream ? TEXT("data: ") + Json + TEXT("\n\n") : Json;
				const TSharedPtr<FJsonObject> Envelope = Tests::ParseJsonRpcResponse(Response);
				TestTrue(TEXT("both response types parse"), Envelope.IsValid());
				if (!Envelope.IsValid()) { continue; }
				const TSharedPtr<FJsonObject>* Result = nullptr;
				TestTrue(TEXT("result exists"), Envelope->TryGetObjectField(TEXT("result"), Result));
				if (Result == nullptr || !Result->IsValid()) { continue; }
				TestEqual(TEXT("description retains its SSE prefix"), (*Result)->GetStringField(TEXT("description")), TEXT("data: ordinary JSON"));
			}
		});
	});

	Describe("EscapeControlCharactersForLog", [this]()
	{
		It("should escape controls in client diagnostic values", [this]()
		{
			struct FCase
			{
				const TCHAR* Name;
				FString Value;
				FString Expected;
			};

			TArray<FCase> Cases = {
				{TEXT("Method"), FString::Printf(TEXT("unknown%cmethod"), TEXT('\r')), TEXT("unknown\\u000Dmethod")},
				{TEXT("Tool"), FString::Printf(TEXT("unknown%ctool"), TEXT('\n')), TEXT("unknown\\u000Atool")},
				{TEXT("Resource"), FString::Printf(TEXT("test:%cresource"), TEXT('\t')), TEXT("test:\\u0009resource")},
				{TEXT("Origin"), FString::Printf(TEXT("http://host%cvalue"), TCHAR(0x001F)), TEXT("http://host\\u001Fvalue")},
				{TEXT("Request identifier"), FString::Printf(TEXT("request%cvalue"), TCHAR(0x007F)), TEXT("request\\u007Fvalue")},
				{TEXT("Next line"), FString::Printf(TEXT("request%cvalue"), TCHAR(0x0085)), TEXT("request\\u0085value")},
				{TEXT("Line separator"), FString::Printf(TEXT("request%cvalue"), TCHAR(0x2028)), TEXT("request\\u2028value")},
				{TEXT("Paragraph separator"), FString::Printf(TEXT("request%cvalue"), TCHAR(0x2029)), TEXT("request\\u2029value")},
				{TEXT("Arabic letter mark"), FString::Printf(TEXT("request%cvalue"), TCHAR(0x061C)), TEXT("request\\u061Cvalue")},
				{TEXT("Left-to-right mark"), FString::Printf(TEXT("request%cvalue"), TCHAR(0x200E)), TEXT("request\\u200Evalue")},
				{TEXT("Right-to-left mark"), FString::Printf(TEXT("request%cvalue"), TCHAR(0x200F)), TEXT("request\\u200Fvalue")},
				{TEXT("Left-to-right embedding"), FString::Printf(TEXT("request%cvalue"), TCHAR(0x202A)), TEXT("request\\u202Avalue")},
				{TEXT("Right-to-left override"), FString::Printf(TEXT("request%cvalue"), TCHAR(0x202E)), TEXT("request\\u202Evalue")},
				{TEXT("Left-to-right isolate"), FString::Printf(TEXT("request%cvalue"), TCHAR(0x2066)), TEXT("request\\u2066value")},
				{TEXT("Pop directional isolate"), FString::Printf(TEXT("request%cvalue"), TCHAR(0x2069)), TEXT("request\\u2069value")},
				{TEXT("Zero width space"), FString::Printf(TEXT("request%cvalue"), TCHAR(0x200B)), TEXT("request\\u200Bvalue")},
				{TEXT("Word joiner"), FString::Printf(TEXT("request%cvalue"), TCHAR(0x2060)), TEXT("request\\u2060value")},
				{TEXT("Byte order mark"), FString::Printf(TEXT("request%cvalue"), TCHAR(0xFEFF)), TEXT("request\\uFEFFvalue")},
				{TEXT("Unpaired high surrogate"), FString::Printf(TEXT("request%cvalue"), TCHAR(0xD800)), TEXT("request\\uD800value")},
				{TEXT("Unpaired low surrogate"), FString::Printf(TEXT("request%cvalue"), TCHAR(0xDFFF)), TEXT("request\\uDFFFvalue")},
				{TEXT("Literal escape"), TEXT("request\\u000Avalue"), TEXT("request\\\\u000Avalue")},
			};
			for (const FCase& Case : Cases)
			{
				TestEqual(*FString::Printf(TEXT("%s should stay on one line"), Case.Name), EscapeControlCharactersForLog(Case.Value), Case.Expected);
			}
		});

		It("should preserve text without controls", [this]()
		{
			TestEqual("Should preserve printable text", EscapeControlCharactersForLog(TEXT("tools/call")), TEXT("tools/call"));
		});
	});


	Describe("IsJsonObjectSerializable", [this]()
	{
		for (const FString Shape : {TEXT("object"), TEXT("array"), TEXT("mixed")})
		{
			for (const int32 Depth : {127, 128, 129})
			{
				It(FString::Printf(TEXT("checks %s container depth %d"), *Shape, Depth), [this, Shape, Depth]()
				{
					const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
					TSharedPtr<FJsonValue> Value = MakeShared<FJsonValueNumber>(0);
					TArray<TSharedPtr<FJsonValue>> Containers;
					for (int32 Level = 1; Level < Depth; ++Level)
					{
						if (Shape == TEXT("array") || (Shape == TEXT("mixed") && Level % 2 == 0)) { Value = MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{Value}); }
						else
						{
							const TSharedRef<FJsonObject> Parent = MakeShared<FJsonObject>();
							Parent->SetField(TEXT("child"), Value);
							Value = MakeShared<FJsonValueObject>(Parent);
						}
						Containers.Add(Value);
					}
					Root->SetField(TEXT("child"), Value);
					ON_SCOPE_EXIT
					{
						Root->RemoveField(TEXT("child"));
						for (const TSharedPtr<FJsonValue>& Container : Containers)
						{
							if (Container->Type == EJson::Object) { Container->AsObject()->Values.Reset(); }
							else { TArray<TSharedPtr<FJsonValue>>* Elements = nullptr; if (Container->TryGetArray(Elements)) { Elements->Reset(); } }
						}
					};
					TestEqual(TEXT("the complete root determines container depth"), Private::IsJsonObjectSerializable(Root), Depth <= MaximumJsonContainerDepth);
					TestTrue(TEXT("validation retains the producer child"), Root->TryGetField(TEXT("child")) == Value);
				});
			}
		}

		for (const FString Shape : {TEXT("object"), TEXT("array"), TEXT("siblings"), TEXT("shared")})
		{
			It(FString::Printf(TEXT("checks %s expanded value budget before scheduling children"), *Shape), [this, Shape]()
			{
				const int32 MaximumValues = 1048576;
				const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
				const TSharedPtr<FJsonValue> Scalar = MakeShared<FJsonValueNumber>(0);
				if (Shape == TEXT("object"))
				{
					Root->Values.Reserve(MaximumValues);
					for (int32 Index = 0; Index < MaximumValues - 1; ++Index) { Root->SetField(FString::FromInt(Index), Scalar); }
				}
				else
				{
					const int32 ElementCount = Shape == TEXT("array") ? MaximumValues - 2 : Shape == TEXT("siblings") ? (MaximumValues - 3) / 2 : (MaximumValues - 4) / 2;
					TArray<TSharedPtr<FJsonValue>> Elements;
					Elements.Init(Scalar, ElementCount);
					const TSharedPtr<FJsonValue> Array = MakeShared<FJsonValueArray>(MoveTemp(Elements));
					if (Shape == TEXT("shared"))
					{
						Root->SetArrayField(TEXT("children"), TArray<TSharedPtr<FJsonValue>>{Array, Array});
					}
					else
					{
						Root->SetField(TEXT("first"), Array);
						if (Shape == TEXT("siblings"))
						{
							TArray<TSharedPtr<FJsonValue>> SiblingElements;
							SiblingElements.Init(Scalar, MaximumValues - 3 - ElementCount);
							Root->SetArrayField(TEXT("second"), MoveTemp(SiblingElements));
						}
					}
				}
				const int32 OriginalFieldCount = Root->Values.Num();
				TestTrue(TEXT("the exact expanded value budget succeeds"), Private::IsJsonObjectSerializable(Root));
				TestEqual(TEXT("validation preserves producer fields"), Root->Values.Num(), OriginalFieldCount);
				if (Shape == TEXT("array") || Shape == TEXT("siblings"))
				{
					TArray<TSharedPtr<FJsonValue>>* Elements = nullptr;
					const TSharedPtr<FJsonValue> Array = Root->TryGetField(Shape == TEXT("array") ? TEXT("first") : TEXT("second"));
					TestTrue(TEXT("the producer array remains accessible"), Array->TryGetArray(Elements));
					if (Elements == nullptr) { return; }
					Elements->Add(Scalar);
					TestFalse(TEXT("one extra expanded value fails"), Private::IsJsonObjectSerializable(Root));
					TestTrue(TEXT("rejection preserves the producer element"), Elements->Last() == Scalar);
				}
				else
				{
					Root->SetField(TEXT("extra"), Scalar);
					TestFalse(TEXT("one extra expanded value fails"), Private::IsJsonObjectSerializable(Root));
					TestTrue(TEXT("rejection preserves the producer value"), Root->TryGetField(TEXT("extra")) == Scalar);
				}
			});
		}

		It("does not accumulate sibling container depths", [this]()
		{
			const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
			TestTrue(TEXT("an empty root is serializable"), Private::IsJsonObjectSerializable(Root));
			Root->SetNumberField(TEXT("scalar"), 0);
			for (int32 Index = 0; Index < 256; ++Index) { Root->SetObjectField(FString::FromInt(Index), MakeShared<FJsonObject>()); }
			TestTrue(TEXT("scalar and sibling fields do not accumulate depth"), Private::IsJsonObjectSerializable(Root));
		});

		It("checks shared containers on each parent path", [this]()
		{
			const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
			const TSharedRef<FJsonObject> Shared = MakeShared<FJsonObject>();
			TArray<TSharedPtr<FJsonObject>> Parents;
			TSharedPtr<FJsonObject> Node = Shared;
			for (int32 Level = 0; Level < MaximumJsonContainerDepth - 1; ++Level)
			{
				const TSharedRef<FJsonObject> Parent = MakeShared<FJsonObject>();
				Parent->SetObjectField(TEXT("child"), Node);
				Parents.Add(Parent);
				Node = Parent;
			}
			ON_SCOPE_EXIT { Root->Values.Reset(); for (const TSharedPtr<FJsonObject>& Parent : Parents) { Parent->RemoveField(TEXT("child")); } };
			Root->SetObjectField(TEXT("shallow"), Shared);
			Root->SetObjectField(TEXT("deep"), Node);
			TestFalse(TEXT("a shallow alias does not exempt a deeper path"), Private::IsJsonObjectSerializable(Root));
			TestTrue(TEXT("validation preserves the shallow alias"), Root->GetObjectField(TEXT("shallow")) == Shared);
			Root->SetObjectField(TEXT("deep"), Parents[Parents.Num() - 2]);
			TestTrue(TEXT("a shared subtree at the boundary succeeds"), Private::IsJsonObjectSerializable(Root));
		});
	});

	Describe("ValidateJsonSyntax", [this]()
	{
		It("counts containers rather than siblings or string delimiters", [this]()
		{
			struct FCase { const TCHAR* Json; int32 Depth; };
			for (const FCase& Case : {FCase{TEXT("0"), 0}, FCase{TEXT("{}"), 1}, FCase{TEXT("[]"), 1}, FCase{TEXT("[{},[],{}]"), 2}, FCase{TEXT("{\"[\\\"]\": [\"}\\\"[\", {}]}"), 3}})
			{
				TestEqual("Exact container depth succeeds", ValidateJsonSyntax(FStringView(Case.Json), Case.Depth), EJsonValidationResult::Valid);
				if (Case.Depth > 0) { TestEqual("One fewer container rejects the input", ValidateJsonSyntax(FStringView(Case.Json), Case.Depth - 1), EJsonValidationResult::DepthLimitExceeded); }
				const FTCHARToUTF8 Utf8Json(Case.Json);
				TestEqual("UTF-8 uses the same container depth", ValidateJsonSyntax(FUtf8StringView(reinterpret_cast<const UTF8CHAR*>(Utf8Json.Get()), Utf8Json.Length()), Case.Depth), EJsonValidationResult::Valid);
			}
		});

		It("distinguishes invalid syntax from early depth rejection", [this]()
		{
			TestEqual("Syntax before a deep value stays invalid", ValidateJsonSyntax(FStringView(TEXT("[x,[[0]]]")), 1), EJsonValidationResult::InvalidSyntax);
			TestEqual("Depth rejection does not validate the suffix", ValidateJsonSyntax(FStringView(TEXT("[[invalid")), 1), EJsonValidationResult::DepthLimitExceeded);
			TestEqual("Trailing commas stay invalid", ValidateJsonSyntax(FStringView(TEXT("[0,]")), 1), EJsonValidationResult::InvalidSyntax);
			TestEqual("Closing delimiters stay invalid", ValidateJsonSyntax(FStringView(TEXT("[{]}")), 2), EJsonValidationResult::InvalidSyntax);
		});

		It("keeps default syntax validation unrestricted", [this]()
		{
			FString Json;
			for (int32 Depth = 0; Depth < 4096; ++Depth) { Json += TEXT("["); }
			Json += TEXT("0");
			for (int32 Depth = 0; Depth < 4096; ++Depth) { Json += TEXT("]"); }
			TestTrue("Default validation accepts deep syntax without constructing a DOM", IsValidJsonSyntax(FStringView(Json)));
			TestEqual("Bounded validation rejects the same string", ValidateJsonSyntax(FStringView(Json), MaximumJsonContainerDepth), EJsonValidationResult::DepthLimitExceeded);
		});
	});

	Describe("IsValidJsonSyntax", [this]()
	{
		It("should validate UTF-32 scalar values", [this]()
		{
			const UTF32CHAR LargestScalar[] = {static_cast<UTF32CHAR>(0x10FFFF)};
			const UTF32CHAR SurrogatePair[] = {static_cast<UTF32CHAR>(0xD83D), static_cast<UTF32CHAR>(0xDE00)};
			const UTF32CHAR AboveScalarRange[] = {static_cast<UTF32CHAR>(0x110000)};
			TestTrue("Should accept the largest UTF-32 scalar value", Private::IsValidJsonCodeUnitSequence(TStringView<UTF32CHAR>(LargestScalar, UE_ARRAY_COUNT(LargestScalar))));
			TestFalse("Should reject UTF-16 surrogate code points in UTF-32", Private::IsValidJsonCodeUnitSequence(TStringView<UTF32CHAR>(SurrogatePair, UE_ARRAY_COUNT(SurrogatePair))));
			TestFalse("Should reject values above the UTF-32 scalar range", Private::IsValidJsonCodeUnitSequence(TStringView<UTF32CHAR>(AboveScalarRange, UE_ARRAY_COUNT(AboveScalarRange))));
		});

		It("should validate UTF-16 surrogate pairs", [this]()
		{
			FString UnpairedHigh = TEXT("\"");
			UnpairedHigh.AppendChar(TCHAR(0xD800));
			UnpairedHigh += TEXT("\"");
			TestFalse("Should reject an unpaired high surrogate", IsValidJsonSyntax(FStringView(UnpairedHigh)));

			FString UnpairedLow = TEXT("\"");
			UnpairedLow.AppendChar(TCHAR(0xDC00));
			UnpairedLow += TEXT("\"");
			TestFalse("Should reject an unpaired low surrogate", IsValidJsonSyntax(FStringView(UnpairedLow)));

			FString Pair = TEXT("\"");
			Pair.AppendChar(TCHAR(0xD83D));
			Pair.AppendChar(TCHAR(0xDE00));
			Pair += TEXT("\"");
			TestEqual("Raw surrogate pair validity follows the character width", IsValidJsonSyntax(FStringView(Pair)), sizeof(TCHAR) == 2);
			TestFalse("Should reject an escaped unpaired high surrogate", IsValidJsonSyntax(FStringView(TEXT("\"\\uD800\""))));
			TestFalse("Should reject an escaped unpaired low surrogate", IsValidJsonSyntax(FStringView(TEXT("\"\\uDC00x\""))));
			TestFalse("Should reject an escaped high surrogate before a non-low surrogate", IsValidJsonSyntax(FStringView(TEXT("\"\\uD800\\u0041\""))));
			TestTrue("Should accept an escaped surrogate pair", IsValidJsonSyntax(FStringView(TEXT("\"\\uD83D\\uDE00\""))));
		});
	});

	Describe("TrimOriginForConfiguration", [this]()
	{
		It("should remove surrounding whitespace and trailing slashes", [this]()
		{
			TestEqual("Should trim configuration syntax", TrimOriginForConfiguration(TEXT("  https://tools.example.com:8080///  ")), TEXT("https://tools.example.com:8080"));
		});

		It("should turn a slash-only entry into an empty entry", [this]()
		{
			TestTrue("Should produce an empty entry", TrimOriginForConfiguration(TEXT("///")).IsEmpty());
		});
	});

	Describe("TryParseBareOrigin", [this]()
	{
		It("should normalize the scheme, host, and default port", [this]()
		{
			FString Host;
			FString NormalizedOrigin;
			TestTrue("Should parse the origin", TryParseBareOrigin(TEXT("HTTP://Example.COM:80"), Host, NormalizedOrigin));
			TestEqual("Should normalize the host", Host, TEXT("example.com"));
			TestEqual("Should remove the default port", NormalizedOrigin, TEXT("http://example.com"));
		});

		It("should keep a bracketed IPv6 host and a non-default port", [this]()
		{
			FString Host;
			FString NormalizedOrigin;
			TestTrue("Should parse the IPv6 origin", TryParseBareOrigin(TEXT("http://[::1]:8080"), Host, NormalizedOrigin));
			TestEqual("Should return the bracketed host", Host, TEXT("[::1]"));
			TestEqual("Should keep the non-default port", NormalizedOrigin, TEXT("http://[::1]:8080"));
		});

		It("should accept the largest valid port", [this]()
		{
			FString Host;
			FString NormalizedOrigin;
			TestTrue("Should parse port 65535", TryParseBareOrigin(TEXT("https://tools.example.com:65535"), Host, NormalizedOrigin));
			TestEqual("Should keep port 65535", NormalizedOrigin, TEXT("https://tools.example.com:65535"));
		});

		It("should reject malformed origins", [this]()
		{
			const TArray<FString> InvalidOrigins = {
				TEXT(""),
				TEXT("tools.example.com"),
				TEXT("http://:8080"),
				TEXT("https://tools.example.com:80abc"),
				TEXT("https://tools.example.com:65536"),
				TEXT("http://user@tools.example.com"),
				TEXT("https://tools.example.com/path"),
				TEXT("https://tools.example.com?q=1"),
				TEXT("https://tools.example.com#fragment"),
				TEXT("http://[::1]trailer"),
				TEXT("\r\nX-Evil:1://tools.example.com"),
				TEXT("1http://tools.example.com")
			};

			for (const FString& InvalidOrigin : InvalidOrigins)
			{
				FString Host;
				FString NormalizedOrigin;
				TestFalse(*FString::Printf(TEXT("Should reject '%s'"), *InvalidOrigin), TryParseBareOrigin(InvalidOrigin, Host, NormalizedOrigin));
			}
		});
	});

	Describe("SafeConvertRelativePathToFull", [this]()
	{
		It("should join base path and filename correctly", [this]()
		{
			FString OutFilePath;
			const bool bResult = SafeConvertRelativePathToFull(TEXT("C:/Base"), TEXT("File.txt"), OutFilePath);
			TestTrue("Should succeed", bResult);
			TestTrue("Path should contain filename", OutFilePath.Contains(TEXT("File.txt")));
			TestTrue("Path should be under base", OutFilePath.Contains(TEXT("Base")));
		});

		It("should succeed for paths under the base directory", [this]()
		{
			FString OutFilePath;
			const bool bResult = SafeConvertRelativePathToFull(TEXT("C:/Base"), TEXT("Sub/File.txt"), OutFilePath);
			TestTrue("Should succeed for subdirectory path", bResult);
			TestFalse("OutFilePath should not be empty", OutFilePath.IsEmpty());
		});

		It("should fail for directory traversal attacks", [this]()
		{
			FString OutFilePath;
			const bool bResult = SafeConvertRelativePathToFull(TEXT("C:/Base"), TEXT("../../Escape/File.txt"), OutFilePath);
			TestFalse("Should fail for traversal", bResult);
		});

		It("should clear OutFilePath on failure", [this]()
		{
			FString OutFilePath = TEXT("should be cleared");
			SafeConvertRelativePathToFull(TEXT("C:/Base"), TEXT("../../Escape/File.txt"), OutFilePath);
			TestTrue("OutFilePath should be empty after failure", OutFilePath.IsEmpty());
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
