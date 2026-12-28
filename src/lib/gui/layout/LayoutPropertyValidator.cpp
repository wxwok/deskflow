/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/layout/LayoutPropertyValidator.h"

#include "gui/config/LayoutClients.h"

#include <QFileInfo>

namespace deskflow::gui {

bool LayoutPropertyValidator::containsControlChars(const QString &text)
{
  for (const QChar ch : text) {
    if (ch.category() == QChar::Other_Control || ch.unicode() < 32) {
      return true;
    }
  }
  return false;
}

ValidationResult LayoutPropertyValidator::origin(int value)
{
  if (value < kMinOrigin || value > kMaxOrigin) {
    return ValidationResult::fail(QStringLiteral("Position must be between %1 and %2.").arg(kMinOrigin).arg(kMaxOrigin)
    );
  }
  return ValidationResult::success();
}

ValidationResult LayoutPropertyValidator::size(int value)
{
  if (value < kMinSize || value > kMaxSize) {
    return ValidationResult::fail(QStringLiteral("Size must be between %1 and %2.").arg(kMinSize).arg(kMaxSize));
  }
  return ValidationResult::success();
}

ValidationResult LayoutPropertyValidator::zOrder(int value)
{
  if (value < kMinZ || value > kMaxZ) {
    return ValidationResult::fail(QStringLiteral("Z-order must be between %1 and %2.").arg(kMinZ).arg(kMaxZ));
  }
  return ValidationResult::success();
}

ValidationResult LayoutPropertyValidator::computerName(const QString &name)
{
  const auto trimmed = name.trimmed();
  if (trimmed.isEmpty()) {
    return ValidationResult::fail(QStringLiteral("Computer name cannot be empty."));
  }
  if (containsControlChars(trimmed)) {
    return ValidationResult::fail(QStringLiteral("Computer name cannot contain control characters."));
  }
  if (!deskflow::isValidLayoutComputerName(trimmed)) {
    return ValidationResult::fail(QStringLiteral("Computer name is not valid."));
  }
  return ValidationResult::success();
}

ValidationResult LayoutPropertyValidator::phoneName(const QString &name, bool allowEmpty)
{
  const auto trimmed = name.trimmed();
  if (trimmed.isEmpty()) {
    return allowEmpty ? ValidationResult::success()
                      : ValidationResult::fail(QStringLiteral("Phone name cannot be empty."));
  }
  if (trimmed.size() > kMaxNameLength) {
    return ValidationResult::fail(QStringLiteral("Phone name is too long."));
  }
  if (containsControlChars(trimmed)) {
    return ValidationResult::fail(QStringLiteral("Phone name cannot contain control characters."));
  }
  return ValidationResult::success();
}

ValidationResult LayoutPropertyValidator::autoHideSeconds(int seconds)
{
  if (seconds < kMinAutoHideSeconds || seconds > kMaxAutoHideSeconds) {
    return ValidationResult::fail(QStringLiteral("Auto-hide delay must be between %1 and %2 seconds.")
                                      .arg(kMinAutoHideSeconds)
                                      .arg(kMaxAutoHideSeconds));
  }
  return ValidationResult::success();
}

ValidationResult LayoutPropertyValidator::executablePath(const QString &path, bool allowEmpty)
{
  const auto trimmed = path.trimmed();
  if (trimmed.isEmpty()) {
    return allowEmpty ? ValidationResult::success()
                      : ValidationResult::fail(QStringLiteral("Executable path cannot be empty."));
  }
  if (containsControlChars(trimmed)) {
    return ValidationResult::fail(QStringLiteral("Executable path cannot contain control characters."));
  }
  const QFileInfo info(trimmed);
  if (!info.exists() || !info.isFile()) {
    return ValidationResult::fail(QStringLiteral("Executable path does not exist."));
  }
  if (!info.isExecutable()) {
    return ValidationResult::fail(QStringLiteral("Path is not an executable file."));
  }
  return ValidationResult::success();
}

} // namespace deskflow::gui
