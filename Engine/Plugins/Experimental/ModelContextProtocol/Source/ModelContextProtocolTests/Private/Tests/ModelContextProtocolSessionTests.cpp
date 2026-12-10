// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolSession.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FModelContextProtocolSessionTests, "AIAssistant.ModelContextProtocol.Session", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolSessionTests)

void FModelContextProtocolSessionTests::Define()
{
	Describe("FModelContextProtocolToolRequestId", [this]()
	{
		It("keeps string case and JSON types distinct", [this]()
		{
			TMap<FModelContextProtocolToolRequestId, int32> Requests;
			const TArray<TSharedPtr<FJsonValue>> Values = {MakeShared<FJsonValueString>(TEXT("case")), MakeShared<FJsonValueString>(TEXT("CASE")), MakeShared<FJsonValueString>(TEXT("1")), MakeShared<FJsonValueNumber>(1)};
			for (int32 Index = 0; Index < Values.Num(); ++Index)
			{
				Requests.Add(FModelContextProtocolToolRequestId(Values[Index]), Index);
			}
			TestEqual("Each wire identity has its own entry", Requests.Num(), Values.Num());
			for (int32 Index = 0; Index < Values.Num(); ++Index)
			{
				TestEqual("Each entry retains its value", Requests.FindRef(FModelContextProtocolToolRequestId(Values[Index])), Index);
				for (int32 OtherIndex = Index + 1; OtherIndex < Values.Num(); ++OtherIndex)
				{
					TestFalse("Different wire identities compare unequal", FModelContextProtocolToolRequestId(Values[Index]) == FModelContextProtocolToolRequestId(Values[OtherIndex]));
				}
			}
		});

		It("compares string bytes after embedded null characters", [this]()
		{
			const FModelContextProtocolToolRequestId First(MakeShared<FJsonValueString>(FString::ConstructFromPtrSize(TEXT("a\0b"), 3)));
			const FModelContextProtocolToolRequestId Second(MakeShared<FJsonValueString>(FString::ConstructFromPtrSize(TEXT("a\0c"), 3)));
			TestFalse("Embedded nulls do not end request identity", First == Second);
			TMap<FModelContextProtocolToolRequestId, int32> Requests;
			Requests.Add(First, 1);
			Requests.Add(Second, 2);
			TestEqual("Both identifiers remain addressable", Requests.Num(), 2);
		});

		const TArray<TPair<FString, FString>> EquivalentNumbers = {{TEXT("1"), TEXT("1.0")}, {TEXT("1"), TEXT("10e-1")}, {TEXT("1e20"), TEXT("100000000000000000000")}, {TEXT("-0"), TEXT("0.000e-99999999999999999999")}, {TEXT("-12e2"), TEXT("-1200.00")}, {TEXT("10e99999999999999999999"), TEXT("1e100000000000000000000")}, {TEXT("0.1e100000000000"), TEXT("1e99999999999")}, {TEXT("1e+000000000000000000001"), TEXT("10")}};
		for (const TPair<FString, FString>& Pair : EquivalentNumbers)
		{
			It(FString::Printf(TEXT("normalizes equal numeric identifiers %s and %s"), *Pair.Key, *Pair.Value), [this, Pair]()
			{
				const FModelContextProtocolToolRequestId First(MakeShared<FJsonValueNumberString>(Pair.Key));
				const FModelContextProtocolToolRequestId Second(MakeShared<FJsonValueNumberString>(Pair.Value));
				TestTrue("The first integer is valid", First.IsValid());
				TestTrue("The second integer is valid", Second.IsValid());
				TestTrue("Equivalent integer spellings compare equal", First == Second);
				TestEqual("Equal integers have equal hashes", GetTypeHash(First), GetTypeHash(Second));
				TMap<FModelContextProtocolToolRequestId, int32> Requests;
				Requests.Add(First, 1);
				Requests.Add(Second, 2);
				TestEqual("Equivalent spellings identify one request", Requests.Num(), 1);
			});
		}

		It("keeps distinct large integers separate", [this]()
		{
			TMap<FModelContextProtocolToolRequestId, int32> Requests;
			const TArray<FString> Numbers = {TEXT("9007199254740992"), TEXT("9007199254740993"), TEXT("18446744073709551616"), TEXT("18446744073709551617"), TEXT("1e99999999999999999999"), TEXT("2e99999999999999999999")};
			for (int32 Index = 0; Index < Numbers.Num(); ++Index)
			{
				Requests.Add(FModelContextProtocolToolRequestId(MakeShared<FJsonValueNumberString>(Numbers[Index])), Index);
			}
			TestEqual("No integer aliases another request", Requests.Num(), Numbers.Num());
			for (int32 Index = 0; Index < Numbers.Num(); ++Index)
			{
				TestEqual("Each integer retains its value", Requests.FindRef(FModelContextProtocolToolRequestId(MakeShared<FJsonValueNumberString>(Numbers[Index]))), Index);
				for (int32 OtherIndex = Index + 1; OtherIndex < Numbers.Num(); ++OtherIndex)
				{
					TestFalse("Different integers compare unequal", FModelContextProtocolToolRequestId(MakeShared<FJsonValueNumberString>(Numbers[Index])) == FModelContextProtocolToolRequestId(MakeShared<FJsonValueNumberString>(Numbers[OtherIndex])));
				}
			}
		});

		for (const double Number : {0.0, -0.0, 1.0, -1200.0, 9007199254740992.0, 1e20})
		{
			It(FString::Printf(TEXT("matches native and exact integer identity %.0f"), Number), [this, Number]()
			{
				const FModelContextProtocolToolRequestId Native(MakeShared<FJsonValueNumber>(Number));
				const FModelContextProtocolToolRequestId Exact(MakeShared<FJsonValueNumberString>(FString::Printf(TEXT("%.0f"), Number)));
				TestTrue("Native and preserved numbers compare equal", Native == Exact);
				TestEqual("Both representations have the same hash", GetTypeHash(Native), GetTypeHash(Exact));
			});
		}

		for (const FString Number : {TEXT("0.1"), TEXT("1.0000000000000001"), TEXT("9007199254740992.5"), TEXT("1e-99999999999999999999"), TEXT("01"), TEXT("+1"), TEXT("1."), TEXT("1e"), TEXT("NaN"), TEXT("Infinity")})
		{
			It(FString::Printf(TEXT("rejects non-integer identity %s"), *Number), [this, Number]()
			{
				const FModelContextProtocolToolRequestId Identifier(MakeShared<FJsonValueNumberString>(Number));
				TestFalse("Invalid numeric identity is rejected", Identifier.IsValid());
			});
		}

		It("rejects non-ID JSON types", [this]()
		{
			TestFalse("A Boolean is not a request identifier", FModelContextProtocolToolRequestId(MakeShared<FJsonValueBoolean>(true)).IsValid());
			TestFalse("Null is not a request identifier", FModelContextProtocolToolRequestId(MakeShared<FJsonValueNull>()).IsValid());
			TestFalse("A fractional native number is not a request identifier", FModelContextProtocolToolRequestId(MakeShared<FJsonValueNumber>(0.1)).IsValid());
		});

		It("keeps invalid JSON value identity", [this]()
		{
			const TSharedPtr<FJsonValue> InvalidValue = MakeShared<FJsonValueBoolean>(true);
			const FModelContextProtocolToolRequestId Identifier(InvalidValue);
			const FModelContextProtocolToolRequestId SameValue(InvalidValue);
			const FModelContextProtocolToolRequestId OtherValue(MakeShared<FJsonValueBoolean>(true));
			TestTrue("The same invalid JSON value has one identity", Identifier == SameValue);
			TestEqual("Equal invalid identifiers have equal hashes", GetTypeHash(Identifier), GetTypeHash(SameValue));
			TestFalse("Separate invalid JSON values stay distinct", Identifier == OtherValue);
		});

		It("should be invalid when default-constructed", [this]()
		{
			FModelContextProtocolToolRequestId RequestId;
			TestFalse("Default-constructed should be invalid", RequestId.IsValid());
		});

		It("should be valid when constructed with a valid FJsonValue", [this]()
		{
			TSharedPtr<FJsonValue> JsonValue = MakeShared<FJsonValueString>(TEXT("request-1"));
			FModelContextProtocolToolRequestId RequestId(JsonValue);
			TestTrue("Should be valid", RequestId.IsValid());
		});

		It("should compare equal for identical string request IDs", [this]()
		{
			TSharedPtr<FJsonValue> ValueA = MakeShared<FJsonValueString>(TEXT("request-1"));
			TSharedPtr<FJsonValue> ValueB = MakeShared<FJsonValueString>(TEXT("request-1"));
			FModelContextProtocolToolRequestId IdA(ValueA);
			FModelContextProtocolToolRequestId IdB(ValueB);
			TestTrue("Same string IDs should compare equal", IdA == IdB);
		});

		It("should compare equal for identical numeric request IDs", [this]()
		{
			TSharedPtr<FJsonValue> ValueA = MakeShared<FJsonValueNumber>(42);
			TSharedPtr<FJsonValue> ValueB = MakeShared<FJsonValueNumber>(42);
			FModelContextProtocolToolRequestId IdA(ValueA);
			FModelContextProtocolToolRequestId IdB(ValueB);
			TestTrue("Same numeric IDs should compare equal", IdA == IdB);
		});

		It("should not compare equal for different IDs", [this]()
		{
			TSharedPtr<FJsonValue> ValueA = MakeShared<FJsonValueString>(TEXT("request-1"));
			TSharedPtr<FJsonValue> ValueB = MakeShared<FJsonValueString>(TEXT("request-2"));
			FModelContextProtocolToolRequestId IdA(ValueA);
			FModelContextProtocolToolRequestId IdB(ValueB);
			TestFalse("Different IDs should not compare equal", IdA == IdB);
		});

		It("should produce consistent hash values for equal IDs", [this]()
		{
			TSharedPtr<FJsonValue> ValueA = MakeShared<FJsonValueString>(TEXT("request-1"));
			TSharedPtr<FJsonValue> ValueB = MakeShared<FJsonValueString>(TEXT("request-1"));
			FModelContextProtocolToolRequestId IdA(ValueA);
			FModelContextProtocolToolRequestId IdB(ValueB);
			TestEqual("Hashes should match for equal IDs", GetTypeHash(IdA), GetTypeHash(IdB));
		});

		It("keeps equal client ids separate across sessions and invocations", [this]()
		{
			const TSharedPtr<FJsonValue> ClientId = MakeShared<FJsonValueNumber>(1);
			const FModelContextProtocolToolRequestId First(ClientId, TEXT("first-session"), 1);
			const FModelContextProtocolToolRequestId OtherSession(ClientId, TEXT("second-session"), 1);
			const FModelContextProtocolToolRequestId Replacement(ClientId, TEXT("first-session"), 2);
			TMap<FModelContextProtocolToolRequestId, int32> Calls;
			Calls.Add(First, 10);
			Calls.Add(OtherSession, 20);
			Calls.Add(Replacement, 30);
			TestEqual("All three invocations remain addressable", Calls.Num(), 3);
			TestEqual("First session retains its original call", Calls.FindRef(First), 10);
			TestEqual("Second session retains its own call", Calls.FindRef(OtherSession), 20);
			TestEqual("Replacement retains its own call", Calls.FindRef(Replacement), 30);
			const FModelContextProtocolToolRequestId Copy(MakeShared<FJsonValueNumber>(1), TEXT("first-session"), 1);
			TestTrue("A copied invocation compares equal", First == Copy);
			TestEqual("A copied invocation has the same hash", GetTypeHash(First), GetTypeHash(Copy));
			TestFalse("A client wire id does not name a tool invocation", First == FModelContextProtocolToolRequestId(ClientId));
		});

		It("keeps sessionless invocation identities separate without a session identifier", [this]()
		{
			const TSharedPtr<FJsonValue> ClientId = MakeShared<FJsonValueNumber>(1);
			const FModelContextProtocolToolRequestId First(ClientId, FGuid::NewGuid());
			const FModelContextProtocolToolRequestId Second(ClientId, FGuid::NewGuid());
			const FModelContextProtocolToolRequestId Copy(MakeShared<FJsonValueNumberString>(TEXT("1.0")), First.InvocationId);
			const FModelContextProtocolToolRequestId WireId(ClientId);
			TestTrue("The invocation identifier is set", First.InvocationId.IsValid());
			TestTrue("No synthetic session identifier is used", First.SessionId.IsEmpty());
			TestEqual("No second serial is needed", First.InvocationSerial, uint64(0));
			TestTrue("An invocation copy compares equal", First == Copy);
			TestEqual("An invocation copy has the same hash", GetTypeHash(First), GetTypeHash(Copy));
			TestFalse("Equal client IDs do not alias invocations", First == Second);
			TestFalse("A client ID alone does not identify an invocation", First == WireId);
			TMap<FModelContextProtocolToolRequestId, int32> Calls;
			Calls.Add(First, 1);
			Calls.Add(Second, 2);
			Calls.Add(Copy, 3);
			TestEqual("Only the copied invocation replaces its map entry", Calls.Num(), 2);
			TestEqual("The copy updates the intended invocation", Calls.FindRef(First), 3);
			TestEqual("The other invocation remains unchanged", Calls.FindRef(Second), 2);
		});
	});

	Describe("FModelContextProtocolRequestState", [this]()
	{
		It("starts empty without a protocol session", [this]()
		{
			FModelContextProtocolRequestState RequestState;
			TestTrue("No requests are active", RequestState.ActiveRequests.IsEmpty());
			TestTrue("No cancelled requests await completion", RequestState.CancelledRequestsPendingCompletion.IsEmpty());
			TestEqual("The invocation counter starts at zero", RequestState.NextInvocationSerial, uint64(0));
		});

		It("keeps equal client ids distinct by invocation without a session id", [this]()
		{
			FModelContextProtocolRequestState RequestState;
			const TSharedPtr<FJsonValue> ClientId = MakeShared<FJsonValueNumber>(1);
			const FModelContextProtocolToolRequestId FirstId(ClientId, FString(), 1);
			const FModelContextProtocolToolRequestId SecondId(ClientId, FString(), 2);
			RequestState.ActiveRequests.Add(FirstId).InvocationSerial = 1;
			RequestState.ActiveRequests.Add(SecondId).InvocationSerial = 2;

			TestEqual("Both invocations remain active", RequestState.ActiveRequests.Num(), 2);
			RequestState.ActiveRequests.Remove(FirstId);
			TestFalse("The first invocation is removed", RequestState.ActiveRequests.Contains(FirstId));
			TestTrue("The second invocation remains active", RequestState.ActiveRequests.Contains(SecondId));
			TestTrue("Removing a request does not create a legacy reservation", RequestState.CancelledRequestsPendingCompletion.IsEmpty());
		});
	});

	Describe("FModelContextProtocolSession", [this]()
	{
		It("should default to Initializing status", [this]()
		{
			FModelContextProtocolSession Session(UE::ModelContextProtocol::EProtocolVersion::Version2025_11_25);
			TestEqual("Default status should be Initializing",
				Session.Status, EModelContextProtocolSessionStatus::Initializing);
		});

		It("should start with empty ActiveRequests", [this]()
		{
			FModelContextProtocolSession Session(UE::ModelContextProtocol::EProtocolVersion::Version2025_11_25);
			TestEqual("ActiveRequests should be empty", Session.RequestState.ActiveRequests.Num(), 0);
		});

		It("keeps request state separate for each legacy session", [this]()
		{
			FModelContextProtocolSession FirstSession(UE::ModelContextProtocol::EProtocolVersion::Version2025_11_25);
			FModelContextProtocolSession SecondSession(UE::ModelContextProtocol::EProtocolVersion::Version2025_11_25);
			FirstSession.ID = TEXT("first");
			SecondSession.ID = TEXT("second");
			FirstSession.Status = EModelContextProtocolSessionStatus::Initialized;
			const FModelContextProtocolToolRequestId RequestId(MakeShared<FJsonValueNumber>(1));
			FModelContextProtocolToolContext& FirstContext = FirstSession.RequestState.ActiveRequests.Add(RequestId);
			FirstContext.InvocationSerial = ++FirstSession.RequestState.NextInvocationSerial;
			FModelContextProtocolToolContext& SecondContext = SecondSession.RequestState.ActiveRequests.Add(RequestId);
			SecondContext.InvocationSerial = ++SecondSession.RequestState.NextInvocationSerial;

			TestEqual("Each session starts its own invocation counter", FirstContext.InvocationSerial, SecondContext.InvocationSerial);
			FirstSession.RequestState.CancelledRequestsPendingCompletion.Add(RequestId, FirstContext.InvocationSerial);
			FirstSession.RequestState.ActiveRequests.Remove(RequestId);
			TestTrue("The first session reserves its cancelled request", FirstSession.RequestState.CancelledRequestsPendingCompletion.Contains(RequestId));
			TestTrue("The second session keeps its active request", SecondSession.RequestState.ActiveRequests.Contains(RequestId));
			TestTrue("The second session has no cancellation reservations", SecondSession.RequestState.CancelledRequestsPendingCompletion.IsEmpty());
			TestEqual("Request changes preserve the first session status", FirstSession.Status, EModelContextProtocolSessionStatus::Initialized);
			TestEqual("Request changes preserve the second session status", SecondSession.Status, EModelContextProtocolSessionStatus::Initializing);
			TestEqual("Request changes preserve the negotiated version", FirstSession.NegotiatedProtocolVersion, UE::ModelContextProtocol::EProtocolVersion::Version2025_11_25);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
