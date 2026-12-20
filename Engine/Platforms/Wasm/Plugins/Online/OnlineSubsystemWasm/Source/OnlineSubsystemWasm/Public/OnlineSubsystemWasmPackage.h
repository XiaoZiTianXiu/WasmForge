// Copyright Epic Games, Inc. All Rights Reserved.

// Can't be #pragma once because OnlineSubsystemPackage.h may redefine PACKAGE_SCOPE

#undef PACKAGE_SCOPE
#ifdef ONLINESUBSYSTEMWASM_PACKAGE
#define PACKAGE_SCOPE public
#else
#define PACKAGE_SCOPE protected
#endif

#ifndef WASM_SUBSYSTEM
#define WASM_SUBSYSTEM FName(TEXT("WASM"))
#endif
