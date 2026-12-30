// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#include "InhibitBackend.h"
#include "LinuxBackend.h"

std::unique_ptr<InhibitBackend> InhibitBackend::create()
{
    return std::make_unique<LinuxBackend>();
}
