/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

namespace deskflow::phone {

//! XWayland toolbar process. Speaks newline JSON on stdin/stdout.
int runPhoneBezelHelper();

} // namespace deskflow::phone
