// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import 'package:epic_common/widgets.dart';
import 'package:flutter/material.dart';

import 'settings_third_party_notice_view.dart';

class VcamSettingsThirdPartyNoticeList extends StatelessWidget {
  const VcamSettingsThirdPartyNoticeList({super.key});

  static const String route = '/third_party';

  @override
  Widget build(BuildContext context) {
    return ThirdPartyNoticeListSettingsPage(
      viewRoute: VcamSettingsThirdPartyNoticeView.route,
    );
  }
}
