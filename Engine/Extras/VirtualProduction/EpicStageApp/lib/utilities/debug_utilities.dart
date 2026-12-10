// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import 'package:epic_common/widgets.dart';
import 'package:logging/logging.dart';

import '../models/navigator_keys.dart';

final _log = Logger('DebugAlert');

/// Show an alert to the user with the given message.
void showDebugAlert(String message) {
  if (rootNavigatorKey.currentContext == null) {
    return;
  }

  _log.info(message);
  InfoModalDialog.show(rootNavigatorKey.currentContext!, message);
}
