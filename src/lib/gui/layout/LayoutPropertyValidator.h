/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QString>

namespace deskflow::gui {

struct ValidationResult
{
  bool ok = true;
  QString message;

  static ValidationResult success()
  {
    return {};
  }

  static ValidationResult fail(const QString &message)
  {
    ValidationResult result;
    result.ok = false;
    result.message = message;
    return result;
  }
};

//! Pure-logic checks for Monitor layout property edits. Never writes config.
class LayoutPropertyValidator
{
public:
  static constexpr int kMinOrigin = -50000;
  static constexpr int kMaxOrigin = 50000;
  static constexpr int kMinSize = 100;
  static constexpr int kMaxSize = 16384;
  static constexpr int kMinZ = -1000;
  static constexpr int kMaxZ = 1000;
  static constexpr int kMinAutoHideSeconds = 1;
  static constexpr int kMaxAutoHideSeconds = 60;
  static constexpr int kMaxNameLength = 255;

  static ValidationResult origin(int value);
  static ValidationResult size(int value);
  static ValidationResult zOrder(int value);
  static ValidationResult computerName(const QString &name);
  static ValidationResult phoneName(const QString &name, bool allowEmpty);
  static ValidationResult autoHideSeconds(int seconds);
  static ValidationResult executablePath(const QString &path, bool allowEmpty = true);
  static bool containsControlChars(const QString &text);
};

} // namespace deskflow::gui
