// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include <type_traits>
#include "Templates/CopyQualifiersAndRefsFromTo.h"

static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int  ,                int  >,                int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int  ,                int  >, const          int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int  ,                int  >,       volatile int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int  ,                int  >, const volatile int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int& ,                int  >,                int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int& ,                int  >, const          int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int& ,                int  >,       volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int& ,                int  >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int&&,                int  >,                int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int&&,                int  >, const          int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int&&,                int  >,       volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int&&,                int  >, const volatile int&&>::value, "");

static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int  , const          int  >, const          int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int  , const          int  >, const          int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int  , const          int  >, const volatile int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int  , const          int  >, const volatile int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int& , const          int  >, const          int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int& , const          int  >, const          int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int& , const          int  >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int& , const          int  >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int&&, const          int  >, const          int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int&&, const          int  >, const          int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int&&, const          int  >, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int&&, const          int  >, const volatile int&&>::value, "");

static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int  ,       volatile int  >,       volatile int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int  ,       volatile int  >, const volatile int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int  ,       volatile int  >,       volatile int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int  ,       volatile int  >, const volatile int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int& ,       volatile int  >,       volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int& ,       volatile int  >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int& ,       volatile int  >,       volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int& ,       volatile int  >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int&&,       volatile int  >,       volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int&&,       volatile int  >, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int&&,       volatile int  >,       volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int&&,       volatile int  >, const volatile int&&>::value, "");

static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int  , const volatile int  >, const volatile int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int  , const volatile int  >, const volatile int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int  , const volatile int  >, const volatile int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int  , const volatile int  >, const volatile int  >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int& , const volatile int  >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int& , const volatile int  >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int& , const volatile int  >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int& , const volatile int  >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int&&, const volatile int  >, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int&&, const volatile int  >, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int&&, const volatile int  >, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int&&, const volatile int  >, const volatile int&&>::value, "");

static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int  ,                int& >,                int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int  ,                int& >, const          int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int  ,                int& >,       volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int  ,                int& >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int& ,                int& >,                int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int& ,                int& >, const          int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int& ,                int& >,       volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int& ,                int& >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int&&,                int& >,                int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int&&,                int& >, const          int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int&&,                int& >,       volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int&&,                int& >, const volatile int& >::value, "");

static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int  , const          int& >, const          int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int  , const          int& >, const          int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int  , const          int& >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int  , const          int& >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int& , const          int& >, const          int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int& , const          int& >, const          int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int& , const          int& >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int& , const          int& >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int&&, const          int& >, const          int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int&&, const          int& >, const          int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int&&, const          int& >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int&&, const          int& >, const volatile int& >::value, "");

static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int  ,       volatile int& >,       volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int  ,       volatile int& >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int  ,       volatile int& >,       volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int  ,       volatile int& >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int& ,       volatile int& >,       volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int& ,       volatile int& >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int& ,       volatile int& >,       volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int& ,       volatile int& >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int&&,       volatile int& >,       volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int&&,       volatile int& >, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int&&,       volatile int& >,       volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int&&,       volatile int& >, const volatile int& >::value, "");

static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int  ,                int&&>,                int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int  ,                int&&>, const          int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int  ,                int&&>,       volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int  ,                int&&>, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int& ,                int&&>,                int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int& ,                int&&>, const          int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int& ,                int&&>,       volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int& ,                int&&>, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int&&,                int&&>,                int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int&&,                int&&>, const          int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int&&,                int&&>,       volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int&&,                int&&>, const volatile int&&>::value, "");

static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int  , const          int&&>, const          int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int  , const          int&&>, const          int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int  , const          int&&>, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int  , const          int&&>, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int& , const          int&&>, const          int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int& , const          int&&>, const          int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int& , const          int&&>, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int& , const          int&&>, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int&&, const          int&&>, const          int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int&&, const          int&&>, const          int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int&&, const          int&&>, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int&&, const          int&&>, const volatile int&&>::value, "");

static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int  ,       volatile int&&>,       volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int  ,       volatile int&&>, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int  ,       volatile int&&>,       volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int  ,       volatile int&&>, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int& ,       volatile int&&>,       volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int& ,       volatile int&&>, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int& ,       volatile int&&>,       volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int& ,       volatile int&&>, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int&&,       volatile int&&>,       volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int&&,       volatile int&&>, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int&&,       volatile int&&>,       volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int&&,       volatile int&&>, const volatile int&&>::value, "");

static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int  , const volatile int&&>, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int  , const volatile int&&>, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int  , const volatile int&&>, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int  , const volatile int&&>, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<               int& , const volatile int&&>, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int& , const volatile int&&>, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int& , const volatile int&&>, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int& , const volatile int&&>, const volatile int& >::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const          int&&, const volatile int&&>, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<      volatile int&&, const volatile int&&>, const volatile int&&>::value, "");
static_assert(std::is_same<TCopyQualifiersAndRefsFromTo_T<const volatile int&&, const volatile int&&>, const volatile int&&>::value, "");
