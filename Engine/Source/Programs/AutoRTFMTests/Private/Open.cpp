// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AutoRTFM.h"
#include "AutoRTFM/Defines.h"
#include "AutoRTFM/Testing.h"
#include "AutoRTFMTestUtils.h"
#include "Catch2Includes.h"

#include <atomic>
#include <catch_amalgamated.hpp>
#include <map>
#include <vector>

namespace
{

AUTORTFM_OPEN static void AssignIntPointer(int* Pointer, int Value, int* LineThatPerformedAssignment = nullptr)
{
    if (LineThatPerformedAssignment) { *LineThatPerformedAssignment = __LINE__ + 1; }
    *Pointer = Value;
}

using FnPtr = void (*)(int* Pointer);

AUTORTFM_OPEN static FnPtr GetFunctionPointer()
{
	auto FnPtr = +[] AUTORTFM_ENABLE (int* Pointer)
	{
		*Pointer = 42;
	};
	return FnPtr;
}

}

TEST_CASE("Open")
{
    bool bDidRun = false;
    REQUIRE(
        AutoRTFM::ETransactionResult::Committed ==
        AutoRTFM::Transact([&]
        {
            AutoRTFM::Open([&] { bDidRun = true; });
            AutoRTFM::Open([&] { REQUIRE(bDidRun); });
        }));
    REQUIRE(bDidRun);
}

TEST_CASE("Open.Large")
{
    int x = 42;
    std::vector<int> v;
    std::map<int, std::vector<int>> m;
    bool bRanOpen = false;
    v.push_back(100);
    m[1].push_back(2);
    m[1].push_back(3);
    m[4].push_back(5);
    m[6].push_back(7);
    m[6].push_back(8);
    m[6].push_back(9);
    REQUIRE(
        AutoRTFM::ETransactionResult::Committed ==
        AutoRTFM::Transact([&] {
            x = 5;

            for (size_t n = 10; n--;)
            {
                v.push_back(2 * n);
            }

            m.clear();
            m[10].push_back(11);
            m[12].push_back(13);
            m[12].push_back(14);

            AutoRTFM::Open([&] {
#if 0
                // These checks are UB, because the open is interacting with transactional data!
                REQUIRE(x == 42);
                REQUIRE(v.size() == 1);
                REQUIRE(v[0] == 100);
                REQUIRE(m.size() == 3);
                REQUIRE(m[1].size() == 2);
                REQUIRE(m[1][0] == 2);
                REQUIRE(m[1][1] == 3);
                REQUIRE(m[4].size() == 1);
                REQUIRE(m[4][0] == 5);
                REQUIRE(m[6].size() == 3);
                REQUIRE(m[6][0] == 7);
                REQUIRE(m[6][1] == 8);
                REQUIRE(m[6][2] == 9);
#endif
                bRanOpen = true;
            });
        }));

    REQUIRE(bRanOpen);
    REQUIRE(x == 5);
    REQUIRE(v.size() == 11);
    REQUIRE(v[0] == 100);
    REQUIRE(v[1] == 18);
    REQUIRE(v[2] == 16);
    REQUIRE(v[3] == 14);
    REQUIRE(v[4] == 12);
    REQUIRE(v[5] == 10);
    REQUIRE(v[6] == 8);
    REQUIRE(v[7] == 6);
    REQUIRE(v[8] == 4);
    REQUIRE(v[9] == 2);
    REQUIRE(v[10] == 0);
    REQUIRE(m.size() == 2);
    REQUIRE(m[10].size() == 1);
    REQUIRE(m[10][0] == 11);
    REQUIRE(m[12].size() == 2);
    REQUIRE(m[12][0] == 13);
    REQUIRE(m[12][1] == 14);
}

TEST_CASE("Open.Atomics")
{
    std::atomic<bool> bDidRun = false;
    REQUIRE(
        AutoRTFM::ETransactionResult::Committed ==
        AutoRTFM::Transact([&]
        {
            AutoRTFM::Open([&] { bDidRun = true; });
            AutoRTFM::Open([&] { REQUIRE(bDidRun); });
        }));
    REQUIRE(bDidRun);
}

TEST_CASE("Open.FunctionPtrFromAlwaysOpenFunction")
{
	FnPtr Func = GetFunctionPointer();

	int Value = 0;

	SECTION("Commit")
	{
		AutoRTFM::Testing::Commit([&]
		{
			Func(&Value);
			REQUIRE(Value == 42);
		});
		REQUIRE(Value == 42);
	}

	SECTION("Abort")
	{
		AutoRTFM::ETransactionResult Result = AutoRTFM::Transact([&]
		{
			Func(&Value);
			REQUIRE(Value == 42);
			AutoRTFM::AbortTransaction();
		});
		REQUIRE(Result == AutoRTFM::ETransactionResult::AbortedByRequest);
		REQUIRE(Value == 0);
	}

	SECTION("Open")
	{
		AutoRTFM::Open([&]
		{
			Func(&Value);
			REQUIRE(Value == 42);
		});
		REQUIRE(Value == 42);
	}
}

struct FReturnFromOpenHelperFlags
{
    struct FMode
    {
        bool bConstructed = false;
        bool bCopyConstructed = false;
        bool bMoveConstructed = false;
    };
    
    FMode Open;
    FMode Closed;
    
    FMode* operator->()
    {
        if (AutoRTFM::IsClosed())
        {
            return &Closed;
        }
        else
        {
            return &Open;
        }
    }
};

template<AutoRTFM::EReturnFromOpenMode Mode>
struct TReturnFromOpenHelper
{
    static constexpr AutoRTFM::EReturnFromOpenMode AutoRTFMReturnFromOpenMode = Mode;

    TReturnFromOpenHelper(FReturnFromOpenHelperFlags& Flags, int Value) : Flags{Flags}, Value{Value}
    {
        Flags->bConstructed = true;
    }

    TReturnFromOpenHelper(const TReturnFromOpenHelper& Other) : Flags{Other.Flags}, Value{Other.Value}
    {
        Flags->bCopyConstructed = true;
    }

    TReturnFromOpenHelper(TReturnFromOpenHelper&& Other) : Flags{Other.Flags}, Value{Other.Value}
    {
        Flags->bMoveConstructed = true;
    }

    TReturnFromOpenHelper& operator = (const TReturnFromOpenHelper& Other) = delete;
    TReturnFromOpenHelper& operator = (TReturnFromOpenHelper&& Other) = delete;

    FReturnFromOpenHelperFlags& Flags;
    int const Value;
};

TEST_CASE("Open.ReturnValue")
{
    static_assert(AutoRTFM::ReturnFromOpenModeFor<int> == AutoRTFM::EReturnFromOpenMode::CopyConstructInClosed);
    static_assert(AutoRTFM::ReturnFromOpenModeFor<float> == AutoRTFM::EReturnFromOpenMode::CopyConstructInClosed);
    static_assert(AutoRTFM::ReturnFromOpenModeFor<int*> == AutoRTFM::EReturnFromOpenMode::CopyConstructInClosed);
    static_assert(AutoRTFM::ReturnFromOpenModeFor<void> == AutoRTFM::EReturnFromOpenMode::CopyConstructInClosed);
    static_assert(AutoRTFM::ReturnFromOpenModeFor<std::string> == AutoRTFM::EReturnFromOpenMode::Unsupported);
    static_assert(AutoRTFM::ReturnFromOpenModeFor<TArray<std::string>> == AutoRTFM::EReturnFromOpenMode::Unsupported);
    static_assert(AutoRTFM::ReturnFromOpenModeFor<TOptional<std::string>> == AutoRTFM::EReturnFromOpenMode::Unsupported);

    SECTION("int")
    {
        int Value = 10;
        AutoRTFM::ETransactionResult Result = AutoRTFM::Transact([&]
            {
                int Got = AutoRTFM::Open([] { return 42; });
                AutoRTFM::Open([&] { Value = Got; });
            });
        REQUIRE(AutoRTFM::ETransactionResult::Committed == Result);
        REQUIRE(42 == Value);
    }

    SECTION("TCHAR*")
    {
        FString Value = TEXT("<unassigned>");
        AutoRTFM::ETransactionResult Result = AutoRTFM::Transact([&]
        {
            // Note: AutoRTFM::Open() is returning a TCHAR*
            FString Got = AutoRTFM::Open([] { return TEXT("meow"); });
            AutoRTFM::Open([&] { Value = Got; });
        });
        REQUIRE(AutoRTFM::ETransactionResult::Committed == Result);
        REQUIRE(Value == TEXT("meow"));
    }

    SECTION("Custom Mode")
    {
        FReturnFromOpenHelperFlags Flags;
        
        SECTION("CopyConstructInClosed")
        {
            using Helper = TReturnFromOpenHelper<AutoRTFM::EReturnFromOpenMode::CopyConstructInClosed>;
            static_assert(AutoRTFM::ReturnFromOpenModeFor<Helper> == AutoRTFM::EReturnFromOpenMode::CopyConstructInClosed);
            AutoRTFM::Testing::Commit([&]
            {
                Helper Closed = AutoRTFM::Open([&] { return Helper{Flags, 42}; });
                REQUIRE(42 == Closed.Value);
                REQUIRE(Flags.Open.bConstructed);
                REQUIRE(!Flags.Open.bCopyConstructed);
                REQUIRE(!Flags.Open.bMoveConstructed);
                REQUIRE(!Flags.Closed.bConstructed);
                REQUIRE(Flags.Closed.bCopyConstructed);
                REQUIRE(!Flags.Closed.bMoveConstructed);
            });
        }

        SECTION("MoveConstructInClosed")
        {
            using Helper = TReturnFromOpenHelper<AutoRTFM::EReturnFromOpenMode::MoveConstructInClosed>;
            static_assert(AutoRTFM::ReturnFromOpenModeFor<Helper> == AutoRTFM::EReturnFromOpenMode::MoveConstructInClosed);
            AutoRTFM::Testing::Commit([&]
            {
                Helper Closed = AutoRTFM::Open([&] { return Helper{Flags, 42}; });
                REQUIRE(42 == Closed.Value);
                REQUIRE(Flags.Open.bConstructed);
                REQUIRE(!Flags.Open.bCopyConstructed);
                REQUIRE(!Flags.Open.bMoveConstructed);
                REQUIRE(!Flags.Closed.bConstructed);
                REQUIRE(!Flags.Closed.bCopyConstructed);
                REQUIRE(Flags.Closed.bMoveConstructed);
            });
        }
    }

    SECTION("Custom Method")
    {
        SECTION("AutoRTFMAssignFromOpenToClosed() by value")
        {
            struct AUTORTFM_ENABLE FMyStruct
            {
                int Value = 0;
                static void AutoRTFMAssignFromOpenToClosed(FMyStruct& Closed, FMyStruct Open)
                {
                    Closed.Value = Open.Value;
                }
            };
            static_assert(AutoRTFM::ReturnFromOpenModeFor<FMyStruct> == AutoRTFM::EReturnFromOpenMode::CustomMethod);

            AutoRTFM::Testing::Commit([&]
            {
                FMyStruct Closed = AutoRTFM::Open([] { return FMyStruct{42}; });
                REQUIRE(42 == Closed.Value);
            });
        }
        SECTION("AutoRTFMAssignFromOpenToClosed() by const-ref")
        {
            struct AUTORTFM_ENABLE FMyStruct
            {
                int Value = 0;
                static void AutoRTFMAssignFromOpenToClosed(FMyStruct& Closed, const FMyStruct& Open)
                {
                    Closed.Value = Open.Value;
                }
            };
            static_assert(AutoRTFM::ReturnFromOpenModeFor<FMyStruct> == AutoRTFM::EReturnFromOpenMode::CustomMethod);

            AutoRTFM::Testing::Commit([&]
            {
                FMyStruct Closed = AutoRTFM::Open([] { return FMyStruct{42}; });
                REQUIRE(42 == Closed.Value);
            });
        }
        SECTION("AutoRTFMAssignFromOpenToClosed() by rvalue-ref")
        {
            struct AUTORTFM_ENABLE FMyStruct
            {
                int Value = 0;
                bool* WasMoved = nullptr;
                static void AutoRTFMAssignFromOpenToClosed(FMyStruct& Closed, FMyStruct&& Open)
                {
                    Closed.Value = Open.Value;
                    *Open.WasMoved = true;
                }
            };
            static_assert(AutoRTFM::ReturnFromOpenModeFor<FMyStruct> == AutoRTFM::EReturnFromOpenMode::CustomMethod);

            AutoRTFM::Testing::Commit([&]
            {
                bool WasMoved = false;
                FMyStruct Closed = AutoRTFM::Open([&] { return FMyStruct{42, &WasMoved}; });
                REQUIRE(true == WasMoved);
                REQUIRE(42 == Closed.Value);
            });
        }
    }

    SECTION("TArray<FString>")
    {
        static_assert(AutoRTFM::ReturnFromOpenModeFor<TArray<FString>> == AutoRTFM::EReturnFromOpenMode::CopyConstructInClosed);

        AutoRTFM::Testing::Commit([&]
        {
            TArray<FString> Array = AutoRTFM::Open([]
            { 
                return TArray{FString{"Hello"}, FString{"World"}};
            });
            REQUIRE(Array.Num() == 2);
            REQUIRE(Array[0] == FString{"Hello"});
            REQUIRE(Array[1] == FString{"World"});
        });
    }

    SECTION("TOptional<int>")
    {
        static_assert(AutoRTFM::ReturnFromOpenModeFor<TOptional<int>> == AutoRTFM::EReturnFromOpenMode::CopyConstructInClosed);

        AutoRTFM::Testing::Commit([&]
        {
            TOptional<int> Optional = AutoRTFM::Open([]
            { 
                return TOptional{42};
            });
            REQUIRE(Optional.IsSet());
            REQUIRE(Optional == 42);
        });
    }

    SECTION("TOptional<TArray<FString>>")
    {
        static_assert(AutoRTFM::ReturnFromOpenModeFor<TOptional<TArray<FString>>> == AutoRTFM::EReturnFromOpenMode::CopyConstructInClosed);
        
        AutoRTFM::Testing::Commit([&]
        {
            TOptional<TArray<FString>> Optional = AutoRTFM::Open([]
            { 
                return TArray{FString{"Hello"}, FString{"World"}};
            });
            REQUIRE(Optional.IsSet());
            REQUIRE(Optional->Num() == 2);
            REQUIRE(Optional.GetValue()[0] == FString{"Hello"});
            REQUIRE(Optional.GetValue()[1] == FString{"World"});
        });
    }
}

#if AUTORTFM_SANITIZER
TEST_CASE("Open.Collision")
{
    AUTORTFM_SCOPED_SANITIZER_MODE_WARN();

    struct FLargeStruct
    {
        int V[256];
    };

    FCaptureWarningContext WarningContext;
    int I = 0;
    int J = 0;
    int SafeToAssignTo = 0;
    int LineThatPerformsConflictingWrite = 0;

#define WRITE_THAT_CAUSES_COLLISION(Statement) Statement; LineThatPerformsConflictingWrite = __LINE__

    SECTION("NoCollision")
    {
        SECTION("Different Memory Locations")
        {
            AutoRTFM::Transact([&]
            {
                I = 42;
                AutoRTFM::Open([&] { J = 24; });
            });

            REQUIRE(I == 42);
            REQUIRE(J == 24);
        }

        SECTION("Transact(Open(RecordOpenWrite()), Open(Assign))")
        {
            AutoRTFM::Transact([&]
            {
                AutoRTFM::Open([&]
                {
                    AutoRTFM::RecordOpenWrite(&I);
                });
                AutoRTFM::Open([&]
                {
                    I = 42;
                });
            });

            REQUIRE(I == 42);
        }

        SECTION("Transact(Transact(Open(RecordOpenWrite())), Open(Assign))")
        {
            AutoRTFM::Transact([&]
            {
                AutoRTFM::Transact([&]
                {
                    AutoRTFM::Open([&]
                    {
                        AutoRTFM::RecordOpenWrite(&I);
                    });
                });

                AutoRTFM::Open([&]
                {
                    I = 42;
                });
            });

            REQUIRE(I == 42);
        }

        SECTION("Transact(Transact(Open(RecordOpenWrite())), Open(RecordOpenWrite()), Open(Assign))")
        {
            AutoRTFM::Transact([&]
            {
                AutoRTFM::Transact([&]
                {
                    AutoRTFM::Open([&]
                    {
                        AutoRTFM::RecordOpenWrite(&I);
                    });
                });
                AutoRTFM::Open([&]
                {
                    AutoRTFM::RecordOpenWrite(&I);
                });
                AutoRTFM::Open([&]
                {
                    I = 24;
                });
            });

            REQUIRE(I == 24);
        }

        SECTION("Transact(Open(RecordOpenWrite()), Open(Assign)) <large>")
        {
            FLargeStruct LargeStruct{};
            AutoRTFM::Transact([&]
            {
                AutoRTFM::Open([&]
                {
                    AutoRTFM::RecordOpenWrite(&LargeStruct);
                });
                AutoRTFM::Open([&]
                {
                    for (int& V : LargeStruct.V)
                    {
                        V = 42;
                    }
                });
            });

            for (int V : LargeStruct.V)
            {
                REQUIRE(V == 42);
            }

        }

        SECTION("Transact(Open(RecordOpenWrite()), Open(RecordOpenWrite()), Open(Assign))")
        {
            AutoRTFM::Transact([&]
            {
                AutoRTFM::Open([&]
                {
                    AutoRTFM::RecordOpenWrite(&I);
                });
                AutoRTFM::Open([&]
                {
                    AutoRTFM::RecordOpenWrite(&I);
                });
                AutoRTFM::Open([&]
                {
                    I = 24;
                });
            });

        }

        SECTION("Transact(Open(RecordOpenWrite()), Open(RecordOpenWrite()), Open(Assign)) <large>")
        {
            FLargeStruct LargeStruct{};
            AutoRTFM::Transact([&]
            {
                AutoRTFM::Open([&]
                {
                    AutoRTFM::RecordOpenWrite(&LargeStruct);
                });
                AutoRTFM::Open([&]
                {
                    AutoRTFM::RecordOpenWrite(&LargeStruct);
                });
                AutoRTFM::Open([&]
                {
                    SafeToAssignTo = 10;

                    LargeStruct.V[255] = 42;

                    SafeToAssignTo = 20;
                });
            });

        }

        SECTION("Transact(Open(Assign), Assign)")
        {
            AutoRTFM::Transact([&]
            {
                AutoRTFM::Open([&] { I = 24; });
                I = 42;
            });

            REQUIRE(I == 42);
        }

        SECTION("Transact(Assign, Open(Transact(Assign)))")
        {
            AutoRTFM::Transact([&]
            {
                I = 24;
                AutoRTFM::Open([&]
                {
                    AutoRTFM::Transact([&]
                    {
                        I = 42;
                    });
                });
            });

            REQUIRE(I == 42);
        }

        SECTION("Transact(Open(Transact(Assign)), Assign)")
        {
            AutoRTFM::Transact([&]
            {
                AutoRTFM::Open([&]
                {
                    AutoRTFM::Transact([&]
                    {
                        I = 24;
                    });
                });
                I = 42;
            });

            REQUIRE(I == 42);
        }
    }

    SECTION("Transact(Assign, Open(Assign))")
    {
        AutoRTFM::Transact([&]
        {
            I = 42;
            AutoRTFM::Open([&]
            {
                SafeToAssignTo = 10;

                WRITE_THAT_CAUSES_COLLISION(I = 24);

                SafeToAssignTo = 20;
            });
        });
    }

    SECTION("Transact(Assign, AUTORTFM_SANITIZER_DISABLE_SCOPE(Open(Assign)))")
    {
        AutoRTFM::Transact([&]
        {
            I = 42;

            AUTORTFM_SANITIZER_DISABLE_SCOPE();

            AutoRTFM::Open([&]
            {
                I = 24; // Sanitizer error silenced by AUTORTFM_SANITIZER_DISABLE_SCOPE()
            });
        });
    }

    SECTION("Transact(Assign, Open(AUTORTFM_SANITIZER_DISABLE_SCOPE(Assign)))")
    {
        AutoRTFM::Transact([&]
        {
            I = 42;

            AutoRTFM::Open([&]
            {
                AUTORTFM_SANITIZER_DISABLE_SCOPE();

                I = 24; // Sanitizer error silenced by AUTORTFM_SANITIZER_DISABLE_SCOPE()
            });
        });
    }

    SECTION("Transact(Assign, Transact(Open(Assign)))")
    {
        AutoRTFM::Transact([&]
        {
            I = 42;
            AutoRTFM::Transact([&]
            {
                AutoRTFM::Open([&]
                {
                    SafeToAssignTo = 10;
                    
                    WRITE_THAT_CAUSES_COLLISION(I = 24);

                    SafeToAssignTo = 20;
                });
            });
        });
    }

    SECTION("Transact(Assign, Transact(Transact(Open(Assign))))")
    {
        AutoRTFM::Transact([&]
        {
            I = 42;
            AutoRTFM::Transact([&]
            {
                AutoRTFM::Transact([&]
                {
                    AutoRTFM::Open([&]
                    {
                        SafeToAssignTo = 10;

                        WRITE_THAT_CAUSES_COLLISION(I = 24);

                        SafeToAssignTo = 20;
                    });
                });
            });
        });
    }

    SECTION("Transact(Transact(Assign, Transact(Open(Assign))))")
    {
        AutoRTFM::Transact([&]
        {
            AutoRTFM::Transact([&]
            {
                I = 42;
                AutoRTFM::Transact([&]
                {
                    AutoRTFM::Open([&]
                    {
                        SafeToAssignTo = 10;

                        WRITE_THAT_CAUSES_COLLISION(I = 24);

                        SafeToAssignTo = 20;
                    });
                });
            });
        });
    }

    SECTION("Transact(Transact(Assign, Open(Assign, Transact())))")
    {
        AutoRTFM::Transact([&]
        {
            I = 42;
            AutoRTFM::Open([&]
            {
                SafeToAssignTo = 10;

                WRITE_THAT_CAUSES_COLLISION(I = 24);

                SafeToAssignTo = 20;

                AutoRTFM::Transact([&] {});
            });
        });
    }

    SECTION("Transact(Transact(Assign, Open(Transact(), Assign)))")
    {
        AutoRTFM::Transact([&]
        {
            I = 42;
            AutoRTFM::Open([&]
            {
                AutoRTFM::Transact([&] {});

                SafeToAssignTo = 10;

                WRITE_THAT_CAUSES_COLLISION(I = 24);

                SafeToAssignTo = 20;
            });
        });
    }

    SECTION("Transact(Assign, CallOpen(Assign))")
    {
        AutoRTFM::Transact([&]
        {
            I = 42;
            AssignIntPointer(&I, 24, &LineThatPerformsConflictingWrite);
        });
    }

    SECTION("Transact(Assign, Transact(CallOpen(Assign)))")
    {
        AutoRTFM::Transact([&]
        {
            I = 42;
            AutoRTFM::Transact([&]
            {
                AssignIntPointer(&I, 24, &LineThatPerformsConflictingWrite);
            });
        });
    }

    SECTION("Transact(Assign, OpenNoSanitize(Assign))")
    {
        AutoRTFM::Transact([&]
        {
            I = 42;
            AutoRTFM::Open<AutoRTFM::EOpenFlags::NoSanitize>([&]
            {
                I = 10;
            });
        });

        REQUIRE(!WarningContext.HasWarnings());
    }

    SECTION("Transact(Assign, Open(Assign, OpenNoSanitize()))")
    {
        AutoRTFM::Transact([&]
        {
            I = 42;
            AutoRTFM::Open([&]
            {
                SafeToAssignTo = 10;

                WRITE_THAT_CAUSES_COLLISION(I = 24);

                SafeToAssignTo = 20;

                AutoRTFM::Open<AutoRTFM::EOpenFlags::NoSanitize>([&]{});
            });
        });
    }

    SECTION("Transact(Assign, Open(Assign, Close(OpenNoSanitize())))")
    {
        AutoRTFM::Transact([&]
        {
            I = 42;
            AutoRTFM::Open([&]
            {
                SafeToAssignTo = 10;

                WRITE_THAT_CAUSES_COLLISION(I = 24);

                SafeToAssignTo = 20;

                std::ignore = AutoRTFM::Close([&]
                {
                    AutoRTFM::Open<AutoRTFM::EOpenFlags::NoSanitize>([&]{});
                });
            });
        });
    }

    SECTION("Multiple closed writes, single spanning open write")
    {
        // Write to Array[0] and Array[2] transactionally (separate intervals),
        // then do an open write spanning the whole array.
        int Array[4] = {};
        AutoRTFM::Transact([&]
        {
            Array[0] = 1;
            Array[2] = 2;
            AutoRTFM::Open([&]
            {
                SafeToAssignTo = 10;
                WRITE_THAT_CAUSES_COLLISION(memset(Array, 0, sizeof(Array)));
                SafeToAssignTo = 20;
            });
        });

        REQUIRE(WarningContext.HasWarningSubstring(TEXT("conflicting transactional write(s)")));
    }

    SECTION("Partial overlap, open write starts before closed write")
    {
        // Write to Array[1..2] transactionally, then do an open write to Array[0..1]
        // which starts before the closed interval (the SOL-8992 scenario).
        int Array[4] = {};
        AutoRTFM::Transact([&]
        {
            Array[1] = 42;
            AutoRTFM::Open([&]
            {
                SafeToAssignTo = 10;
                WRITE_THAT_CAUSES_COLLISION(memset(&Array[0], 0, 2 * sizeof(int))); // write to Array[0..1]
                SafeToAssignTo = 20;
            });
        });
    }

    if (LineThatPerformsConflictingWrite > 0)
    {
        REQUIRE(WarningContext.HasWarningSubstring(AutoRTFMTestUtils::kMemoryModifiedInOpenWarning));
#if UE_BUILD_DEBUG // Inlining can cause line numbers to differ.
        FString ExpectedFileAndLine = FString::Printf(TEXT("%hs:%d"), __FILE__, LineThatPerformsConflictingWrite);
        // Trim away directory part of ExpectedFileAndLine, as the slash format
        // may differ by OS delimiter / backtrace library.
        ExpectedFileAndLine.ReplaceInline(TEXT("\\"), TEXT("/"));
        int32 LastSlash;
        if (ExpectedFileAndLine.FindLastChar(TEXT('/'), LastSlash))
        {
            ExpectedFileAndLine.RightChopInline(LastSlash + 1);
        }
        REQUIRE(WarningContext.HasWarningSubstring(ExpectedFileAndLine));
#endif // UE_BUILD_DEBUG
    }
    else
    {
        REQUIRE(!WarningContext.HasWarnings());
    }
}
#endif // AUTORTFM_SANITIZER

TEST_CASE("Open.OpenBehavior.OnCommit")
{
    SECTION("SameAsClosed.FromOpen.Commit")
    {
        int Value = 55;
        AutoRTFM::Testing::Commit([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::OnCommit<AutoRTFM::EOpenBehavior::SameAsClosed>([&Value]
                {
                    Value = 77;
                });
                // Default behavior would run the work immediately here; SameAsClosed
                // defers it until commit.
                REQUIRE(Value == 55);
            });
            REQUIRE(Value == 55);
        });
        REQUIRE(Value == 77);
    }

    SECTION("SameAsClosed.FromOpen.Abort")
    {
        int Value = 55;
        AutoRTFM::Testing::Abort([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::OnCommit<AutoRTFM::EOpenBehavior::SameAsClosed>([&Value]
                {
                    Value = 77;
                });
            });
            AutoRTFM::AbortTransaction();
        });
        REQUIRE(Value == 55);
    }

    SECTION("Default.FromOpen.RunsImmediately")
    {
        int Value = 55;
        AutoRTFM::Testing::Commit([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::OnCommit([&Value]
                {
                    Value = 77;
                });
                REQUIRE(Value == 77);
            });
        });
        REQUIRE(Value == 77);
    }

    SECTION("SameAsClosed.NoTransaction.RunsImmediately")
    {
        int Value = 55;
        AutoRTFM::OnCommit<AutoRTFM::EOpenBehavior::SameAsClosed>([&Value]
        {
            Value = 77;
        });
        REQUIRE(Value == 77);
    }
}

TEST_CASE("Open.OpenBehavior.OnPreAbort")
{
    AUTORTFM_SCOPED_DISABLE_RETRY();

    SECTION("SameAsClosed.FromOpen.Abort")
    {
        int Value = 55;
        AutoRTFM::Testing::Abort([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::OnPreAbort<AutoRTFM::EOpenBehavior::SameAsClosed>([&Value]
                {
                    Value = 77;
                });
            });
            AutoRTFM::AbortTransaction();
        });
        REQUIRE(Value == 77);
    }

    SECTION("SameAsClosed.FromOpen.Commit")
    {
        int Value = 55;
        AutoRTFM::Testing::Commit([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::OnPreAbort<AutoRTFM::EOpenBehavior::SameAsClosed>([&Value]
                {
                    Value = 77;
                });
            });
        });
        REQUIRE(Value == 55);
    }

    SECTION("Default.FromOpen.Ignored")
    {
        int Value = 55;
        AutoRTFM::Testing::Abort([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::OnPreAbort([&Value]
                {
                    Value = 77;
                });
            });
            AutoRTFM::AbortTransaction();
        });
        REQUIRE(Value == 55);
    }
}

TEST_CASE("Open.OpenBehavior.OnAbort")
{
    AUTORTFM_SCOPED_DISABLE_RETRY();

    SECTION("SameAsClosed.FromOpen.Abort")
    {
        int Value = 55;
        AutoRTFM::Testing::Abort([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::OnAbort<AutoRTFM::EOpenBehavior::SameAsClosed>([&Value]
                {
                    Value = 77;
                });
            });
            AutoRTFM::AbortTransaction();
        });
        REQUIRE(Value == 77);
    }

    SECTION("SameAsClosed.FromOpen.Commit")
    {
        int Value = 55;
        AutoRTFM::Testing::Commit([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::OnAbort<AutoRTFM::EOpenBehavior::SameAsClosed>([&Value]
                {
                    Value = 77;
                });
            });
        });
        REQUIRE(Value == 55);
    }

    SECTION("Default.FromOpen.Ignored")
    {
        int Value = 55;
        AutoRTFM::Testing::Abort([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::OnAbort([&Value]
                {
                    Value = 77;
                });
            });
            AutoRTFM::AbortTransaction();
        });
        REQUIRE(Value == 55);
    }

    SECTION("SameAsClosed.NoTransaction.Ignored")
    {
        int Value = 55;
        AutoRTFM::OnAbort<AutoRTFM::EOpenBehavior::SameAsClosed>([&Value]
        {
            Value = 77;
        });
        REQUIRE(Value == 55);
    }

    SECTION("SameAsClosed.FromOpen.LIFO")
    {
        int Order = 0;
        int FirstRanAt = -1;
        int SecondRanAt = -1;
        AutoRTFM::Testing::Abort([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::OnAbort<AutoRTFM::EOpenBehavior::SameAsClosed>([&]
                {
                    FirstRanAt = Order++;
                });
                AutoRTFM::OnAbort<AutoRTFM::EOpenBehavior::SameAsClosed>([&]
                {
                    SecondRanAt = Order++;
                });
            });
            AutoRTFM::AbortTransaction();
        });
        // OnAbort handlers run in LIFO order.
        REQUIRE(SecondRanAt == 0);
        REQUIRE(FirstRanAt == 1);
    }
}

TEST_CASE("Open.OpenBehavior.OnComplete")
{
    SECTION("SameAsClosed.FromOpen.Commit")
    {
        int Value = 55;
        AutoRTFM::Testing::Commit([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::OnComplete<AutoRTFM::EOpenBehavior::SameAsClosed>([&Value]
                {
                    Value = 77;
                });
            });
        });
        REQUIRE(Value == 77);
    }

    SECTION("SameAsClosed.FromOpen.Abort")
    {
        int Value = 55;
        AutoRTFM::Testing::Abort([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::OnComplete<AutoRTFM::EOpenBehavior::SameAsClosed>([&Value]
                {
                    Value = 77;
                });
            });
            AutoRTFM::AbortTransaction();
        });
        REQUIRE(Value == 77);
    }

    SECTION("Default.FromOpen.Ignored")
    {
        int Value = 55;
        AutoRTFM::Testing::Commit([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::OnComplete([&Value]
                {
                    Value = 77;
                });
            });
        });
        REQUIRE(Value == 55);
    }
}

TEST_CASE("Open.OpenBehavior.OnRetry")
{
    SECTION("SameAsClosed.FromOpen.NoCascade")
    {
        int Value = 55;
        AutoRTFM::Testing::Commit([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::OnRetry<AutoRTFM::EOpenBehavior::SameAsClosed>([&Value]
                {
                    Value = 77;
                });
            });
        });
        // OnRetry only fires under cascading retry; a plain commit does not run it.
        REQUIRE(Value == 55);
    }
}

TEST_CASE("Open.OpenBehavior.PushOnCommitHandler")
{
    static int OpenBehaviorCommitKey;

    SECTION("SameAsClosed.FromOpen.Commit")
    {
        int Value = 55;
        AutoRTFM::Testing::Commit([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::PushOnCommitHandler<AutoRTFM::EOpenBehavior::SameAsClosed>(
                    &OpenBehaviorCommitKey, [&Value]
                {
                    Value = 77;
                });
            });
        });
        REQUIRE(Value == 77);
    }

    SECTION("SameAsClosed.FromOpen.PoppedFromOpen")
    {
        int Value = 55;
        AutoRTFM::Testing::Commit([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::PushOnCommitHandler<AutoRTFM::EOpenBehavior::SameAsClosed>(
                    &OpenBehaviorCommitKey, [&Value]
                {
                    Value = 77;
                });
                AutoRTFM::PopOnCommitHandler<AutoRTFM::EOpenBehavior::SameAsClosed>(
                    &OpenBehaviorCommitKey);
            });
        });
        REQUIRE(Value == 55);
    }

    SECTION("SameAsClosed.FromOpen.PopAllFromOpen")
    {
        int Value = 55;
        AutoRTFM::Testing::Commit([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::PushOnCommitHandler<AutoRTFM::EOpenBehavior::SameAsClosed>(
                    &OpenBehaviorCommitKey, [&Value]
                {
                    Value = 77;
                });
                AutoRTFM::PushOnCommitHandler<AutoRTFM::EOpenBehavior::SameAsClosed>(
                    &OpenBehaviorCommitKey, [&Value]
                {
                    Value = 88;
                });
                AutoRTFM::PopAllOnCommitHandlers<AutoRTFM::EOpenBehavior::SameAsClosed>(
                    &OpenBehaviorCommitKey);
            });
        });
        REQUIRE(Value == 55);
    }

    SECTION("Default.FromOpen.Ignored")
    {
        int Value = 55;
        AutoRTFM::Testing::Commit([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::PushOnCommitHandler(&OpenBehaviorCommitKey, [&Value]
                {
                    Value = 77;
                });
            });
        });
        REQUIRE(Value == 55);
    }

    SECTION("Closed.PoppedFromOpen.SameAsClosed")
    {
        int Value = 55;
        AutoRTFM::Testing::Commit([&]
        {
            AutoRTFM::PushOnCommitHandler(&OpenBehaviorCommitKey, [&Value]
            {
                Value = 77;
            });
            AutoRTFM::Open([&]
            {
                AutoRTFM::PopOnCommitHandler<AutoRTFM::EOpenBehavior::SameAsClosed>(
                    &OpenBehaviorCommitKey);
            });
        });
        REQUIRE(Value == 55);
    }
}

TEST_CASE("Open.OpenBehavior.PushOnAbortHandler")
{
    static int OpenBehaviorAbortKey;

    SECTION("SameAsClosed.FromOpen.Abort")
    {
        int Value = 55;
        AutoRTFM::Testing::Abort([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::PushOnAbortHandler<AutoRTFM::EOpenBehavior::SameAsClosed>(
                    &OpenBehaviorAbortKey, [&Value]
                {
                    Value = 77;
                });
            });
            AutoRTFM::AbortTransaction();
        });
        REQUIRE(Value == 77);
    }

    SECTION("SameAsClosed.FromOpen.PoppedFromOpen")
    {
        int Value = 55;
        AutoRTFM::Testing::Abort([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::PushOnAbortHandler<AutoRTFM::EOpenBehavior::SameAsClosed>(
                    &OpenBehaviorAbortKey, [&Value]
                {
                    Value = 77;
                });
                AutoRTFM::PopOnAbortHandler<AutoRTFM::EOpenBehavior::SameAsClosed>(
                    &OpenBehaviorAbortKey);
            });
            AutoRTFM::AbortTransaction();
        });
        REQUIRE(Value == 55);
    }

    SECTION("SameAsClosed.FromOpen.PopAllFromOpen")
    {
        int Value = 55;
        AutoRTFM::Testing::Abort([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::PushOnAbortHandler<AutoRTFM::EOpenBehavior::SameAsClosed>(
                    &OpenBehaviorAbortKey, [&Value]
                {
                    Value = 77;
                });
                AutoRTFM::PushOnAbortHandler<AutoRTFM::EOpenBehavior::SameAsClosed>(
                    &OpenBehaviorAbortKey, [&Value]
                {
                    Value = 88;
                });
                AutoRTFM::PopAllOnAbortHandlers<AutoRTFM::EOpenBehavior::SameAsClosed>(
                    &OpenBehaviorAbortKey);
            });
            AutoRTFM::AbortTransaction();
        });
        REQUIRE(Value == 55);
    }

    SECTION("Default.FromOpen.Ignored")
    {
        int Value = 55;
        AutoRTFM::Testing::Abort([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::PushOnAbortHandler(&OpenBehaviorAbortKey, [&Value]
                {
                    Value = 77;
                });
            });
            AutoRTFM::AbortTransaction();
        });
        REQUIRE(Value == 55);
    }

    SECTION("Closed.PoppedFromOpen.SameAsClosed")
    {
        int Value = 55;
        AutoRTFM::Testing::Abort([&]
        {
            AutoRTFM::PushOnAbortHandler(&OpenBehaviorAbortKey, [&Value]
            {
                Value = 77;
            });
            AutoRTFM::Open([&]
            {
                AutoRTFM::PopOnAbortHandler<AutoRTFM::EOpenBehavior::SameAsClosed>(
                    &OpenBehaviorAbortKey);
            });
            AutoRTFM::AbortTransaction();
        });
        REQUIRE(Value == 55);
    }

    SECTION("SameAsClosed.FromOpen.PoppedFromClosed")
    {
        int Value = 55;
        AutoRTFM::Testing::Abort([&]
        {
            AutoRTFM::Open([&]
            {
                AutoRTFM::PushOnAbortHandler<AutoRTFM::EOpenBehavior::SameAsClosed>(
                    &OpenBehaviorAbortKey, [&Value]
                {
                    Value = 77;
                });
            });
            AutoRTFM::PopOnAbortHandler(&OpenBehaviorAbortKey);
            AutoRTFM::AbortTransaction();
        });
        REQUIRE(Value == 55);
    }
}

enum ECStyleEnum { A, B };
enum class EBoolEnum : bool { A, B };
enum class E8BitEnum : uint8_t { A, B };
enum class E16BitEnum : uint16_t { A, B };
enum class E32BitEnum : uint32_t { A, B };
enum class E64BitEnum : uint64_t { A, B };

TEMPLATE_TEST_CASE("Open.Enums", "", ECStyleEnum, EBoolEnum, E8BitEnum, E16BitEnum, E32BitEnum, E64BitEnum)
{
	using EnumType = TestType;

	AutoRTFM::Testing::Commit([]
	{
		const EnumType Enum = AutoRTFM::Open([] { return EnumType::A; });
		REQUIRE(Enum != EnumType::B);
	});
}
