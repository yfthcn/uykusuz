#pragma once

#include <QString>

// Dil kodu doğrulaması.
//
// Neden gerekli: kod doğrudan "<dizin>/<kod>.json" yol birleştirmesine giriyor.
// Doğrulanmazsa "--lang ../../../x" ile arama dizinlerinin dışına çıkılabilir.
namespace LangCode {

// Kabul: "tr", "en", "fil", "pt_BR" — yani 2-3 küçük harf, isteğe bağlı
// "_" + 2 büyük harf. Ayıraç, nokta ve büyük/küçük harf karışımı reddedilir.
bool isValid(const QString &code);

}  // namespace LangCode
