// SPDX-FileCopyrightText: 2026 kaktusdev
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>
#include <QStringList>

// Komut satırını ilk "--" ayıracında böler ve ayıraç öncesini sınıflandırır.
//
// Neden ayrı bir modül: "uykusuz run -- ./betik.sh stop" çağrısında "stop"
// sarılan komuta aittir, Uykusuz'un kendi komutu değildir. Ayıraçtan sonrasını
// tarayan her kontrol (CLI tespiti, --help, --version, toggle/stop/start)
// sarılan komutun argümanlarını yanlışlıkla kendine mal eder.
//
// Neden sınıflandırma (view) gerekli: token'lara düz contains() ile bakmak
// SEÇENEK DEĞERLERİNİ de komut sanır — "uykusuz run --name stop" çağrısı
// çalışan GUI'ye STOP gönderirdi, "run --name help" yardım basıp çıkardı.
// Alt komut yalnızca İLK POZİSYONEL token'dır; değer alan seçeneklerin
// değerleri atlanarak bulunur.
namespace ArgSplit {

struct Result {
    QStringList before;          // ayıraçtan önce (Uykusuz'a ait)
    QStringList after;           // ayıraçtan sonra (sarılan komut, ayıraçsız)
};

// Yalnızca İLK "--" ayıraç sayılır; sonrakiler sarılan komuta aittir.
Result split(const QStringList &args);

struct CliView {
    QString command;             // ilk pozisyonel token (yoksa boş)
    QStringList options;         // '-' ile başlayan, değer olmayan token'lar
                                 // ("--opt=deger" biçimi "--opt" olarak girer)
};

// split().before üzerinde çalışır; argv[0] içermemelidir.
// Değer alan seçenekler (-f/--for, -n/--name, --lang ...) CliOptions'tan,
// yani parser'ın kendi tablosundan gelir.
CliView view(const QStringList &beforeArgs);

}  // namespace ArgSplit
