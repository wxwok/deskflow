/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/phone/PhoneStore.h"

#include "common/Settings.h"

namespace deskflow::phone {

namespace {

constexpr auto kIdsKey = "androidPhones/ids";
constexpr auto kLegacyIdsKey = "internalConfig/phones/ids";

void copyGroup(QSettings &from, const QString &fromGroup, QSettings &to, const QString &toGroup)
{
  QVariantMap values;
  QList<PhoneApp> apps;
  from.beginGroup(fromGroup);
  for (const auto &key : from.childKeys()) {
    values.insert(key, from.value(key));
  }
  const int count = from.beginReadArray(QStringLiteral("apps"));
  for (int index = 0; index < count; ++index) {
    from.setArrayIndex(index);
    PhoneApp app;
    app.packageName = from.value(QStringLiteral("package")).toString();
    app.label = from.value(QStringLiteral("label"), app.packageName).toString();
    apps.append(app);
  }
  from.endArray();
  from.endGroup();

  to.beginGroup(toGroup);
  for (auto it = values.cbegin(); it != values.cend(); ++it) {
    to.setValue(it.key(), it.value());
  }
  to.beginWriteArray(QStringLiteral("apps"), apps.size());
  for (int index = 0; index < apps.size(); ++index) {
    to.setArrayIndex(index);
    to.setValue(QStringLiteral("package"), apps.at(index).packageName);
    to.setValue(QStringLiteral("label"), apps.at(index).label);
  }
  to.endArray();
  to.endGroup();
}

} // namespace

PhoneStore::PhoneStore(QSettings &settings) : m_settings(settings)
{
  migrateLegacy();
}

bool PhoneStore::mirrorsAppSettings() const
{
  return &m_settings == &Settings::store();
}

void PhoneStore::mirrorToProxy()
{
  if (!mirrorsAppSettings()) {
    return;
  }
  // QSettings objects for the same INI file share one cache. Snapshot first,
  // because removing the group on the proxy also clears the store.
  const auto ids = m_settings.value(QLatin1String(kIdsKey)).toStringList();
  QList<PhoneRecord> records;
  for (const auto &id : ids) {
    if (!id.isEmpty()) {
      records.append(readGroup(id));
    }
  }

  auto &proxy = Settings::proxy().get();
  proxy.remove(QStringLiteral("androidPhones"));
  proxy.remove(QStringLiteral("internalConfig/phones"));
  if (!ids.isEmpty()) {
    proxy.setValue(QLatin1String(kIdsKey), ids);
  }
  for (const auto &record : records) {
    proxy.beginGroup(groupFor(record.id));
    proxy.setValue(QStringLiteral("label"), record.label);
    proxy.setValue(QStringLiteral("model"), record.model);
    proxy.setValue(QStringLiteral("customLabel"), record.customLabel);
    proxy.setValue(QStringLiteral("wirelessEndpoint"), record.wirelessEndpoint);
    proxy.setValue(QStringLiteral("placed"), record.placed);
    proxy.setValue(QStringLiteral("originX"), record.originX);
    proxy.setValue(QStringLiteral("originY"), record.originY);
    proxy.setValue(QStringLiteral("width"), record.width);
    proxy.setValue(QStringLiteral("height"), record.height);
    proxy.setValue(QStringLiteral("displayId"), record.displayId);
    proxy.setValue(QStringLiteral("pinned"), record.pinned);
    proxy.setValue(QStringLiteral("hideMode"), record.hideMode);
    proxy.setValue(QStringLiteral("hideModeBeforePin"), record.hideModeBeforePin);
    proxy.setValue(QStringLiteral("autoHideDelayMs"), record.autoHideDelayMs);
    proxy.setValue(QStringLiteral("keyboardHintSeen"), record.keyboardHintSeen);
    proxy.setValue(QStringLiteral("audioMuted"), record.audioMuted);
    proxy.beginWriteArray(QStringLiteral("apps"), record.apps.size());
    for (int index = 0; index < record.apps.size(); ++index) {
      proxy.setArrayIndex(index);
      proxy.setValue(QStringLiteral("package"), record.apps.at(index).packageName);
      proxy.setValue(QStringLiteral("label"), record.apps.at(index).label);
    }
    proxy.endArray();
    proxy.endGroup();
  }
  proxy.sync();
  m_settings.sync();
}

void PhoneStore::migrateLegacy()
{
  if (m_settings.contains(QLatin1String(kIdsKey))) {
    return;
  }
  const auto ids = m_settings.value(QLatin1String(kLegacyIdsKey)).toStringList();
  if (ids.isEmpty() && !m_settings.contains(QStringLiteral("internalConfig/phones"))) {
    return;
  }
  m_settings.setValue(QLatin1String(kIdsKey), ids);
  for (const auto &id : ids) {
    if (!id.isEmpty()) {
      copyGroup(m_settings, legacyGroupFor(id), m_settings, groupFor(id));
    }
  }
  m_settings.remove(QStringLiteral("internalConfig/phones"));
  m_settings.sync();
  mirrorToProxy();
}

QString PhoneStore::groupFor(const QString &id) const
{
  return QStringLiteral("androidPhones/%1").arg(storageKeyForId(id));
}

QString PhoneStore::legacyGroupFor(const QString &id) const
{
  return QStringLiteral("internalConfig/phones/%1").arg(storageKeyForId(id));
}

PhoneRecord PhoneStore::readGroup(const QString &id)
{
  PhoneRecord record;
  record.id = id;
  m_settings.beginGroup(groupFor(id));
  record.label = m_settings.value(QStringLiteral("label"), id).toString();
  record.model = m_settings.value(QStringLiteral("model")).toString();
  record.customLabel = m_settings.value(QStringLiteral("customLabel"), false).toBool();
  record.wirelessEndpoint = m_settings.value(QStringLiteral("wirelessEndpoint")).toString();
  record.placed = m_settings.value(QStringLiteral("placed"), false).toBool();
  record.originX = m_settings.value(QStringLiteral("originX"), 0).toInt();
  record.originY = m_settings.value(QStringLiteral("originY"), 0).toInt();
  record.width = m_settings.value(QStringLiteral("width"), 1080).toInt();
  record.height = m_settings.value(QStringLiteral("height"), 2640).toInt();
  record.displayId = m_settings.value(QStringLiteral("displayId"), -1).toInt();
  record.pinned = m_settings.value(QStringLiteral("pinned"), false).toBool();
  record.hideMode = normalizePhoneHideMode(m_settings.value(QStringLiteral("hideMode")).toString());
  record.hideModeBeforePin = normalizePhoneHideMode(m_settings.value(QStringLiteral("hideModeBeforePin")).toString());
  if (record.hideModeBeforePin == QLatin1String("pin")) {
    record.hideModeBeforePin = QStringLiteral("focus_loss");
  }
  record.autoHideDelayMs = clampPhoneAutoHideDelayMs(m_settings.value(QStringLiteral("autoHideDelayMs"), 3000).toInt());
  if (record.pinned) {
    record.hideMode = QStringLiteral("pin");
  } else if (record.hideMode == QLatin1String("pin")) {
    record.hideMode = record.hideModeBeforePin;
  }
  record.keyboardHintSeen = m_settings.value(QStringLiteral("keyboardHintSeen"), false).toBool();
  record.audioMuted = m_settings.value(QStringLiteral("audioMuted"), false).toBool();
  const int count = m_settings.beginReadArray(QStringLiteral("apps"));
  for (int index = 0; index < count; ++index) {
    m_settings.setArrayIndex(index);
    PhoneApp app;
    app.packageName = m_settings.value(QStringLiteral("package")).toString();
    app.label = m_settings.value(QStringLiteral("label"), app.packageName).toString();
    if (!app.packageName.isEmpty()) {
      record.apps.append(app);
    }
  }
  m_settings.endArray();
  m_settings.endGroup();
  return record;
}

QList<PhoneRecord> PhoneStore::phones()
{
  QList<PhoneRecord> records;
  const auto ids = m_settings.value(QLatin1String(kIdsKey)).toStringList();
  for (const auto &id : ids) {
    if (!id.isEmpty()) {
      records.append(readGroup(id));
    }
  }
  return records;
}

std::optional<PhoneRecord> PhoneStore::phone(const QString &id)
{
  const auto ids = m_settings.value(QLatin1String(kIdsKey)).toStringList();
  if (!ids.contains(id)) {
    return std::nullopt;
  }
  return readGroup(id);
}

void PhoneStore::save(const PhoneRecord &record)
{
  if (record.id.isEmpty()) {
    return;
  }
  auto ids = m_settings.value(QLatin1String(kIdsKey)).toStringList();
  if (!ids.contains(record.id)) {
    ids.append(record.id);
    m_settings.setValue(QLatin1String(kIdsKey), ids);
  }
  m_settings.beginGroup(groupFor(record.id));
  m_settings.setValue(QStringLiteral("label"), record.label);
  m_settings.setValue(QStringLiteral("model"), record.model);
  m_settings.setValue(QStringLiteral("customLabel"), record.customLabel);
  m_settings.setValue(QStringLiteral("wirelessEndpoint"), record.wirelessEndpoint);
  m_settings.setValue(QStringLiteral("placed"), record.placed);
  m_settings.setValue(QStringLiteral("originX"), record.originX);
  m_settings.setValue(QStringLiteral("originY"), record.originY);
  m_settings.setValue(QStringLiteral("width"), record.width);
  m_settings.setValue(QStringLiteral("height"), record.height);
  m_settings.setValue(QStringLiteral("displayId"), record.displayId);
  m_settings.setValue(QStringLiteral("pinned"), record.pinned || record.hideMode == QLatin1String("pin"));
  m_settings.setValue(QStringLiteral("hideMode"), normalizePhoneHideMode(record.hideMode));
  m_settings.setValue(QStringLiteral("hideModeBeforePin"), normalizePhoneHideMode(record.hideModeBeforePin));
  m_settings.setValue(QStringLiteral("autoHideDelayMs"), clampPhoneAutoHideDelayMs(record.autoHideDelayMs));
  m_settings.setValue(QStringLiteral("keyboardHintSeen"), record.keyboardHintSeen);
  m_settings.setValue(QStringLiteral("audioMuted"), record.audioMuted);
  m_settings.beginWriteArray(QStringLiteral("apps"), record.apps.size());
  for (int index = 0; index < record.apps.size(); ++index) {
    m_settings.setArrayIndex(index);
    m_settings.setValue(QStringLiteral("package"), record.apps.at(index).packageName);
    m_settings.setValue(QStringLiteral("label"), record.apps.at(index).label);
  }
  m_settings.endArray();
  m_settings.endGroup();
  m_settings.remove(QStringLiteral("internalConfig/phones"));
  m_settings.sync();
  mirrorToProxy();
}

void PhoneStore::remove(const QString &id)
{
  auto ids = m_settings.value(QLatin1String(kIdsKey)).toStringList();
  ids.removeAll(id);
  if (ids.isEmpty()) {
    m_settings.remove(QLatin1String(kIdsKey));
  } else {
    m_settings.setValue(QLatin1String(kIdsKey), ids);
  }
  m_settings.remove(groupFor(id));
  m_settings.remove(legacyGroupFor(id));
  m_settings.sync();
  mirrorToProxy();
}

void PhoneStore::setApps(const QString &id, const QList<PhoneApp> &apps)
{
  auto record = phone(id);
  if (!record.has_value()) {
    return;
  }
  record->apps = apps;
  save(*record);
}

} // namespace deskflow::phone
