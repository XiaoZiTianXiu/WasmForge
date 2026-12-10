// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import 'package:epic_common/widgets.dart';
import 'package:flutter/material.dart';

class VcamSettingsThirdPartyNoticeView extends StatelessWidget {
  const VcamSettingsThirdPartyNoticeView({super.key});

  static const String route = '/third_party/view';

  @override
  Widget build(BuildContext context) {
    return ThirdPartyNoticeViewSettingsPage();
  }
}
