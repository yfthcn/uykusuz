// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>

#include <memory>

// Inhibit interface. The app's implementation is LinuxBackend (logind);
// tests inject a fake.
class InhibitBackend {
public:
    virtual ~InhibitBackend() = default;

    // alsoScreen: ekran karartma/kilit de engellensin mi.
    // Dönüş: UYKU engelinin kurulup kurulmadığı. Ekran engeli ayrıca
    // screenInhibited() ile sorulur — ikisi bağımsız başarısız olabilir.
    // On false nothing is held, not even a screen inhibitor.
    virtual bool acquire(bool alsoScreen, const QString &why) = 0;
    virtual void release() = 0;
    virtual bool suspend() = 0;
    virtual bool hibernate() = 0;
    virtual bool powerOff() = 0;

    // acquire(alsoScreen=true) çağrısında ekran engeli gerçekten tutuldu mu.
    virtual bool screenInhibited() const = 0;

    virtual QString name() const = 0;        // "logind" vb.
    QString lastError() const { return m_lastError; }

    // Creates the LinuxBackend; never null.
    static std::unique_ptr<InhibitBackend> create();

protected:
    QString m_lastError;
};
