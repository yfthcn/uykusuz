// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>

// Oturum açılışında sessiz başlatma — XDG autostart .desktop dosyası.
//
// MainWindow'dan ayrıldı: dosya biçimi ve kaçış kuralları test edilebilir
// olmalı, üstelik yazma hatası artık sessizce yutulmuyor.
namespace Autostart {

// ~/.config/autostart/uykusuz.desktop (from PathRegistry)
QString defaultPath();

// Desktop Entry spesifikasyonuna uygun Exec satırı: yol çift tırnak içinde,
// "%" alan kodu olarak yorumlanmasın diye "%%" olarak kaçışlanır.
QString execLine(const QString &appPath);
// The quoted program part of such a line (also used for the installed
// .desktop file).
QString quotedExec(const QString &appPath);

bool isEnabled(const QString &path);

// Başarısızlıkta false döner (dizin açılamadı, dosya yazılamadı).
bool setEnabled(const QString &path, bool on, const QString &appPath);

}  // namespace Autostart
